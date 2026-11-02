"""Read-only Windows Bonjour API probe, without printing device service names."""
import ctypes as c
import argparse
import json
import os
import select
import time


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--dll', default=os.path.join(os.environ['SystemRoot'], 'System32', 'dnssd.dll'))
    a = p.parse_args()
    dll = c.WinDLL(a.dll)
    ref = c.c_void_p()
    callbacks = []
    callback_type = c.WINFUNCTYPE(None, c.c_void_p, c.c_uint32, c.c_uint32, c.c_int32, c.c_char_p, c.c_char_p, c.c_char_p, c.c_void_p)

    @callback_type
    def callback(sdref, flags, interface, error, name, regtype, domain, context):
        callbacks.append({'error': error, 'interface': interface, 'added': bool(flags & 2), 'type': regtype.decode(errors='replace') if regtype else None})

    dll.DNSServiceBrowse.argtypes = [c.POINTER(c.c_void_p), c.c_uint32, c.c_uint32, c.c_char_p, c.c_char_p, callback_type, c.c_void_p]
    dll.DNSServiceBrowse.restype = c.c_int32
    dll.DNSServiceRefSockFD.argtypes = [c.c_void_p]
    dll.DNSServiceRefSockFD.restype = c.c_size_t
    dll.DNSServiceProcessResult.argtypes = [c.c_void_p]
    dll.DNSServiceProcessResult.restype = c.c_int32
    dll.DNSServiceRefDeallocate.argtypes = [c.c_void_p]
    result = dll.DNSServiceBrowse(c.byref(ref), 0, 0, b'_apple-mobdev2._tcp', b'local.', callback, None)
    processing = []
    if result == 0:
        try:
            fd = dll.DNSServiceRefSockFD(ref)
            end = time.monotonic() + 8
            while time.monotonic() < end:
                ready, _, _ = select.select([fd], [], [], 0.5)
                if ready:
                    code = dll.DNSServiceProcessResult(ref)
                    processing.append(code)
                    if code != 0:
                        break
        finally:
            dll.DNSServiceRefDeallocate(ref)
    print(json.dumps({'dll': a.dll, 'browseError': result, 'processResults': processing, 'callbacks': callbacks, 'limitation': 'Discovery API only; no authentication, pairing or installation tested.'}, indent=2))


if __name__ == '__main__':
    main()
