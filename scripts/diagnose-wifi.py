"""Read-only mDNS probe for Apple Wi-Fi device services; omits device instance names."""
import argparse
import json
import socket
import struct
import time

SERVICES = ('_apple-mobdev2._tcp.local', '_apple-mobdev._tcp.local')


def encode(name):
    return b''.join(bytes([len(x)]) + x.encode('ascii') for x in name.split('.')) + b'\0'


def name_at(data, offset, seen=None):
    seen = set() if seen is None else seen
    if offset in seen:
        raise ValueError('DNS compression cycle')
    seen.add(offset)
    labels = []
    while data[offset]:
        length = data[offset]
        if length & 0xC0 == 0xC0:
            pointer = ((length & 0x3F) << 8) | data[offset + 1]
            label, _ = name_at(data, pointer, seen)
            labels.append(label)
            return '.'.join(labels), offset + 2
        if length > 63:
            raise ValueError('Invalid label')
        offset += 1
        labels.append(data[offset:offset+length].decode('utf-8', errors='replace'))
        offset += length
    return '.'.join(labels), offset + 1


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--local-ip', required=True)
    p.add_argument('--seconds', type=int, default=6, choices=range(1, 31))
    a = p.parse_args()
    found = set()
    responses = set()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind((a.local_ip, 0))
        s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(a.local_ip))
        s.settimeout(0.5)
        for service in SERVICES:
            question = struct.pack('!6H', 0, 0, 1, 0, 0, 0) + encode(service) + struct.pack('!HH', 12, 0x8001)
            s.sendto(question, ('224.0.0.251', 5353))
        end = time.monotonic() + a.seconds
        while time.monotonic() < end:
            try:
                data, peer = s.recvfrom(65535)
            except socket.timeout:
                continue
            responses.add(peer[0])
            try:
                _, _, nq, na, ns, ne = struct.unpack_from('!6H', data)
                offset = 12
                for _ in range(nq):
                    _, offset = name_at(data, offset)
                    offset += 4
                for _ in range(na + ns + ne):
                    name, offset = name_at(data, offset)
                    kind, cls, ttl, size = struct.unpack_from('!HHIH', data, offset)
                    offset += 10
                    for service in SERVICES:
                        if name.lower().endswith(service):
                            port = struct.unpack_from('!HHH', data, offset)[2] if kind == 33 and size >= 6 else None
                            found.add((peer[0], service, kind, port))
                    offset += size
            except (ValueError, IndexError, struct.error):
                continue
    print(json.dumps({'localIPv4': a.local_ip, 'responseIPs': sorted(responses), 'appleRecords': [{'sourceIPv4': ip, 'service': service, 'recordType': kind, 'port': port} for ip, service, kind, port in sorted(found, key=str)], 'limitation': 'No response does not prove isolation or a disabled phone service; UI discovery and real refresh must be tested.'}, indent=2))


if __name__ == '__main__':
    main()
