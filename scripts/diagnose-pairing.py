"""USB pairing/wireless flags diagnosis. Requires isolated pymobiledevice3 environment.

Never prints identifiers/credentials. Does not create a new pairing or change flags.
--reannounce sends only the documented BonjourServiceChanged notification.
"""
import argparse
import asyncio
import json
import logging
import os
from pathlib import Path


async def main():
    p = argparse.ArgumentParser()
    p.add_argument('--reannounce', action='store_true')
    p.add_argument('--host', help='Test existing pairing directly over this phone IPv4, without creating a pairing')
    p.add_argument('--compare-advertised-mac', action='store_true', help='Report only whether Bonjour MAC matches existing pairing MAC')
    a = p.parse_args()
    logging.disable(logging.CRITICAL)
    from pymobiledevice3.lockdown import create_using_usbmux, create_using_tcp
    result = {}
    lockdown = None
    comparison_record = None
    try:
        cache = Path(__file__).resolve().parents[1] / '.local' / 'pmd-pairing'
        if a.host:
            import re
            folder = Path(os.environ.get('PROGRAMDATA', 'C:/ProgramData')) / 'Apple' / 'Lockdown'
            candidates = [f for f in folder.glob('*.plist') if re.fullmatch(r'[0-9a-fA-F-]{24,40}', f.stem)]
            if len(candidates) != 1:
                raise ValueError('Expected exactly one existing device pairing; no automatic selection')
            from pymobiledevice3.pair_records import get_usbmux_pairing_record
            comparison_record = await get_usbmux_pairing_record(candidates[0].stem)
            result['systemPairingRecordAvailable'] = comparison_record is not None
            lockdown = await create_using_tcp(hostname=a.host, identifier=candidates[0].stem, autopair=False, pair_record=comparison_record, pairing_records_cache_folder=cache)
        else:
            lockdown = await create_using_usbmux(autopair=False, connection_type='USB', pairing_records_cache_folder=cache)
        result['existingPairingValidated'] = bool(lockdown.paired)
        if lockdown.paired:
            for key in ('EnableWifiConnections', 'EnableWifiDebugging', 'SupportsWifiSyncing'):
                try:
                    value = await lockdown.get_value(domain='com.apple.mobile.wireless_lockdown', key=key)
                    result[key] = value if isinstance(value, (bool, int)) else None
                except Exception as e:
                    result[key] = {'errorType': type(e).__name__}
            if a.reannounce:
                from pymobiledevice3.services.notification_proxy import NotificationProxyService
                async with NotificationProxyService(lockdown) as proxy:
                    await proxy.notify_post('com.apple.mobile.lockdown.BonjourServiceChanged')
                result['reannouncementNotificationSent'] = True
        if a.compare_advertised_mac and a.host:
            from pymobiledevice3.bonjour import iter_browse_mobdev2
            stored = (comparison_record or {}).get('WiFiMACAddress')
            result['pairingHasWifiMac'] = bool(stored)
            comparisons = []
            async for answer in iter_browse_mobdev2(timeout=4):
                if any(addr.ip == a.host for addr in answer.addresses):
                    announced = answer.instance.split('@', 1)[0]
                    comparisons.append(announced.lower() == str(stored).lower())
            result['advertisedMacMatchesPairing'] = comparisons
    except Exception as e:
        result['diagnosticErrorType'] = type(e).__name__
    finally:
        if lockdown is not None:
            await lockdown.close()
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    asyncio.run(main())
