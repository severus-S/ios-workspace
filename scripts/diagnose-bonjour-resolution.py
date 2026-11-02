"""Read-only native Bonjour browse -> resolve -> address query. Omits all device names."""
import argparse
import asyncio
import ctypes as c
import json
import os
import select
import socket
import time
from pathlib import Path


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--dll', default=os.path.join(os.environ['SystemRoot'], 'System32', 'dnssd.dll'))
    p.add_argument('--compare-pairing-mac', action='store_true', help='Only report whether discovered MAC matches the system existing pair record')
    a = p.parse_args()
    dll = c.WinDLL(a.dll)
    refs, events, endpoints = [], [], []
    announced_macs = []
    browse_cb = c.WINFUNCTYPE(None, c.c_void_p, c.c_uint32, c.c_uint32, c.c_int32, c.c_char_p, c.c_char_p, c.c_char_p, c.c_void_p)
    resolve_cb = c.WINFUNCTYPE(None, c.c_void_p, c.c_uint32, c.c_uint32, c.c_int32, c.c_char_p, c.c_char_p, c.c_uint16, c.c_uint16, c.c_void_p, c.c_void_p)
    addr_cb = c.WINFUNCTYPE(None, c.c_void_p, c.c_uint32, c.c_uint32, c.c_int32, c.c_char_p, c.c_void_p, c.c_uint32, c.c_void_p)
    dll.DNSServiceBrowse.argtypes = [c.POINTER(c.c_void_p), c.c_uint32, c.c_uint32, c.c_char_p, c.c_char_p, browse_cb, c.c_void_p]
    dll.DNSServiceResolve.argtypes = [c.POINTER(c.c_void_p), c.c_uint32, c.c_uint32, c.c_char_p, c.c_char_p, c.c_char_p, resolve_cb, c.c_void_p]
    dll.DNSServiceGetAddrInfo.argtypes = [c.POINTER(c.c_void_p), c.c_uint32, c.c_uint32, c.c_uint32, c.c_char_p, addr_cb, c.c_void_p]
    dll.DNSServiceRefSockFD.argtypes = [c.c_void_p]
    dll.DNSServiceRefSockFD.restype = c.c_size_t
    dll.DNSServiceProcessResult.argtypes = [c.c_void_p]
    dll.DNSServiceRefDeallocate.argtypes = [c.c_void_p]

    @addr_cb
    def address(sdref, flags, interface, error, hostname, raw, ttl, ctx):
        if error or not raw:
            events.append({'stage': 'address', 'error': error})
            return
        family = c.c_ushort.from_address(raw).value
        if family == socket.AF_INET:
            ip = socket.inet_ntop(family, c.string_at(raw+4, 4))
        elif family == socket.AF_INET6:
            ip = socket.inet_ntop(family, c.string_at(raw+8, 16))
        else:
            return
        endpoints.append((family, ip, interface))
        events.append({'stage': 'address', 'error': error, 'family': 'IPv4' if family == socket.AF_INET else 'IPv6', 'ipv4': ip if family == socket.AF_INET else None, 'ipv6LinkLocal': ip.lower().startswith('fe80:') if family == socket.AF_INET6 else None})

    @resolve_cb
    def resolved(sdref, flags, interface, error, fullname, host, port, txtlen, txt, ctx):
        events.append({'stage': 'resolve', 'error': error, 'port': socket.ntohs(port)})
        if not error:
            ref = c.c_void_p()
            code = dll.DNSServiceGetAddrInfo(c.byref(ref), 0, interface, 0, host, address, None)
            events.append({'stage': 'startAddressQuery', 'error': code})
            if code == 0:
                refs.append(ref)

    @browse_cb
    def browsed(sdref, flags, interface, error, name, regtype, domain, ctx):
        events.append({'stage': 'browse', 'error': error, 'added': bool(flags & 2)})
        if not error and flags & 2:
            if name and b'@' in name:
                announced_macs.append(name.decode(errors='replace').split('@', 1)[0].lower())
            ref = c.c_void_p()
            code = dll.DNSServiceResolve(c.byref(ref), 0, interface, name, regtype, domain, resolved, None)
            events.append({'stage': 'startResolve', 'error': code})
            if code == 0:
                refs.append(ref)

    ref = c.c_void_p()
    code = dll.DNSServiceBrowse(c.byref(ref), 0, 0, b'_apple-mobdev2._tcp', b'local.', browsed, None)
    if code == 0:
        refs.append(ref)
    events.append({'stage': 'startBrowse', 'error': code})
    try:
        end = time.monotonic() + 10
        while refs and time.monotonic() < end:
            by_fd = {dll.DNSServiceRefSockFD(r): r for r in refs}
            readable, _, _ = select.select(list(by_fd), [], [], 0.5)
            for fd in readable:
                result = dll.DNSServiceProcessResult(by_fd[fd])
                if result:
                    events.append({'stage': 'process', 'error': result})
                    return
    finally:
        for r in refs:
            dll.DNSServiceRefDeallocate(r)
    checks = []
    for family, ip, interface in set(endpoints):
        s = socket.socket(family, socket.SOCK_STREAM)
        s.settimeout(2)
        try:
            target = (ip, 62078) if family == socket.AF_INET else (ip, 62078, 0, interface)
            s.connect(target)
            success = True
        except OSError:
            success = False
        finally:
            s.close()
        checks.append({'family': 'IPv4' if family == socket.AF_INET else 'IPv6', 'tcp62078': success})
    output = {'dll': a.dll, 'events': events, 'connections': checks, 'limitation': 'Discovery resolution and TCP only; no authentication or installation tested.'}
    if a.compare_pairing_mac:
        import re
        from pymobiledevice3.pair_records import get_usbmux_pairing_record
        folder = Path(os.environ.get('PROGRAMDATA', 'C:/ProgramData')) / 'Apple' / 'Lockdown'
        candidates = [f for f in folder.glob('*.plist') if re.fullmatch(r'[0-9a-fA-F-]{24,40}', f.stem)]
        if len(candidates) == 1:
            record = asyncio.run(get_usbmux_pairing_record(candidates[0].stem))
            stored = (record or {}).get('WiFiMACAddress')
            output['pairingHasWifiMac'] = bool(stored)
            output['advertisedMacMatchesSystemPairing'] = [m == str(stored).lower() for m in announced_macs]
            valid_mac = lambda value: isinstance(value, str) and bool(re.fullmatch(r'[0-9a-fA-F]{2}(?::[0-9a-fA-F]{2}){5}', value))
            normalize = lambda value: str(value).lower().replace(':', '').replace('-', '')
            output['storedMacFormatValid'] = valid_mac(stored)
            output['advertisedMacFormatsValid'] = [valid_mac(m) for m in announced_macs]
            output['normalizedMacMatches'] = [normalize(m) == normalize(stored) for m in announced_macs]
        else:
            output['pairingComparison'] = 'Not run: requires exactly one existing device pairing'
    print(json.dumps(output, indent=2))


if __name__ == '__main__':
    main()
