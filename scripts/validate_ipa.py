"""Validate actual ZIP payload, plist, arm64 Mach-O and checksums; never signs."""
import argparse
import hashlib
import json
import plistlib
import struct
import zipfile
from pathlib import Path


def validate_executable(archive, root, info):
    exe = info["CFBundleExecutable"]
    assert exe and '/' not in exe and '\\' not in exe, "Unsafe executable name"
    binary = archive.read(root + exe)
    assert len(binary) >= 32, "Empty/truncated executable"
    magic, cpu, subtype, filetype = struct.unpack_from('<IIII', binary)
    assert magic == 0xFEEDFACF and cpu == 0x0100000C and filetype == 2, "Expected thin arm64 MH_EXECUTE Mach-O"


def validate(path, expected_bundle=None, *, keyboard=False):
    path = Path(path)
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None, "Corrupt ZIP entry"
        names = z.namelist()
        assert all(not n.startswith('/') and '..' not in n.split('/') for n in names), "Unsafe archive path"
        plists = [n for n in names if n.startswith("Payload/") and n.endswith(".app/Info.plist") and n.count('/') == 2]
        assert len(plists) == 1, "Expected one Payload/*.app/Info.plist"
        root = plists[0].rsplit('/', 1)[0] + '/'
        info = plistlib.loads(z.read(plists[0]))
        for key in ("CFBundleIdentifier", "CFBundleExecutable", "CFBundleVersion", "CFBundleShortVersionString", "MinimumOSVersion"):
            assert info.get(key), f"Missing {key}"
        assert info.get("CFBundlePackageType") == "APPL", "Not an application"
        assert info.get("CFBundleSupportedPlatforms") == ["iPhoneOS"], "Not an iPhoneOS build"
        assert 1 in info.get("UIDeviceFamily", []), "iPhone unsupported"
        if expected_bundle:
            assert info["CFBundleIdentifier"] == expected_bundle, "Bundle ID mismatch"
        validate_executable(z, root, info)
        if keyboard:
            extensions = [n for n in names if n.startswith(root + "PlugIns/") and n.endswith(".appex/Info.plist") and n.count('/') == 4]
            assert len(extensions) == 1, "Expected exactly one embedded keyboard extension"
            extension = plistlib.loads(z.read(extensions[0]))
            assert extension.get("CFBundlePackageType") == "XPC!", "Keyboard package type mismatch"
            assert extension.get("CFBundleIdentifier") == info["CFBundleIdentifier"] + ".keyboard", "Keyboard bundle ID mismatch"
            for field in ("CFBundleVersion", "CFBundleShortVersionString", "MinimumOSVersion", "CFBundleSupportedPlatforms"):
                assert extension.get(field) == info[field], f"Keyboard {field} mismatch"
            metadata = extension["NSExtension"]
            assert metadata["NSExtensionPointIdentifier"] == "com.apple.keyboard-service", "Wrong extension point"
            assert metadata["NSExtensionPrincipalClass"].endswith(".KeyboardController"), "Wrong keyboard principal class"
            assert metadata["NSExtensionAttributes"].get("RequestsOpenAccess") is True, "Open Access flag missing"
            keyboard_root = extensions[0].rsplit('/', 1)[0] + '/'
            validate_executable(z, keyboard_root, extension)
            with z.open(keyboard_root + "T9.graylex") as lexicon:
                assert lexicon.read(8) == b"GRAYT9\x01\x00", "Offline lexicon missing or corrupt"
            assert keyboard_root + "RimeIce-COPYING.txt" in names, "Offline lexicon license missing"
        return {"ipa": path.name, "sha256": hashlib.sha256(path.read_bytes()).hexdigest(), "bundleId": info["CFBundleIdentifier"], "version": info["CFBundleShortVersionString"], "build": info["CFBundleVersion"], "minimumOS": info["MinimumOSVersion"], "architecture": "arm64", "signatureValidation": "not performed; Windows structural validation only"}


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('ipa')
    p.add_argument('--bundle-id')
    p.add_argument('--keyboard', action='store_true')
    a = p.parse_args()
    print(json.dumps(validate(a.ipa, a.bundle_id, keyboard=a.keyboard), indent=2))
