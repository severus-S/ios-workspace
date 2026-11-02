"""Read-only Apple device service listing. Never reads pairing records or prints serials."""
import json
import plistlib
import socket
import struct


def readn(s, size):
    data = b''
    while len(data) < size:
        chunk = s.recv(size - len(data))
        if not chunk:
            raise RuntimeError('Short usbmux reply')
        data += chunk
    return data


def main():
    payload = plistlib.dumps({'MessageType': 'ListDevices', 'ClientVersionString': 'iOSWorkspaceDiagnostic', 'ProgName': 'iOSWorkspaceDiagnostic', 'kLibUSBMuxVersion': 3})
    with socket.create_connection(('127.0.0.1', 27015), 3) as s:
        s.settimeout(3)
        s.sendall(struct.pack('<IIII', len(payload)+16, 1, 8, 1) + payload)
        size, version, kind, tag = struct.unpack('<IIII', readn(s, 16))
        if not 16 <= size <= 1048576 or kind != 8:
            raise RuntimeError('Unexpected usbmux reply')
        reply = plistlib.loads(readn(s, size-16))
    devices = []
    for device in reply.get('DeviceList', []):
        props = device.get('Properties', {})
        devices.append({'connectionType': props.get('ConnectionType'), 'productId': props.get('ProductID'), 'networkAddressPresent': bool(props.get('NetworkAddress'))})
    print(json.dumps({'replyKeys': list(reply.keys()), 'resultCode': reply.get('Number'), 'devices': devices, 'limitation': 'Device registration only; does not test pairing or signing.'}, indent=2))


if __name__ == '__main__':
    main()
