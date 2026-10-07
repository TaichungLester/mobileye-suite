"""Send one explicitly marked diagnostic heartbeat to each agreed backend.

This runs on the PC, not on the ESP32. HTTP200 is not proof of database storage.
"""
import argparse
import concurrent.futures
import json
import ssl
import time
import urllib.error
import urllib.request
import uuid

URLS = [
    'https://www.csbus.com.tw/Api_Adas_ScheTime.aspx',
    'https://www.matificial.com/Api_Adas_ScheTime.aspx',
]

class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mac', required=True)
    parser.add_argument('--send', action='store_true', help='Explicitly authorize actual POSTs')
    args = parser.parse_args()
    now = time.time_ns() // 1_000_000
    event_id = f'{args.mac}-TEST-{uuid.uuid4().hex}'
    body = {
        'schema_version': 'adas.v1', 'mac': args.mac, 'message_type': 'batch',
        'config_version': 1, 'sent_time_ms': now,
        'test_mode': True, 'test_origin': 'pc_api_probe_not_esp32',
        'data': [{
            'event_id': event_id, 'version': 1, 'code': 'DEVICE_STATUS',
            'config_version': 1, 'time_valid': True, 'time_source': 'device',
            'start_time_ms': now, 'last_seen_time_ms': now,
            'start_uptime_ms': 0, 'last_seen_uptime_ms': 0,
            'speed_kph': None, 'headway_valid': False, 'headway_sec': None,
            'estimated_distance_m': None, 'can_valid_mask': 0, 'fault_bits': 16,
            'firmware_version': '0.1.0-PC-API-TEST', 'test_mode': True,
            'dropped_heartbeat': 0, 'dropped_state': 0, 'dropped_event': 0,
            'persistence_errors': 0, 'upload_interval_sec': 20,
            'heartbeat_interval_sec': 300,
        }],
    }
    print('EVENT_ID:', event_id, flush=True)
    print('PAYLOAD:', json.dumps(body, ensure_ascii=False), flush=True)
    if not args.send:
        print('Dry run only. Use --send to POST.')
        return
    encoded = json.dumps(body, separators=(',', ':')).encode('utf-8')

    def post(url):
        req = urllib.request.Request(url, data=encoded, method='POST',
                                     headers={'Content-Type': 'application/json'})
        opener = urllib.request.build_opener(NoRedirect(),
            urllib.request.HTTPSHandler(context=ssl.create_default_context()))
        started = time.monotonic()
        try:
            with opener.open(req, timeout=20) as response:
                return {'url': url, 'status': response.status,
                        'content_type': response.headers.get('Content-Type'),
                        'body': response.read(4096).decode('utf-8', errors='replace'),
                        'elapsed_sec': round(time.monotonic()-started, 2)}
        except urllib.error.HTTPError as error:
            return {'url': url, 'status': error.code,
                    'body': error.read(4096).decode('utf-8', errors='replace')}
        except Exception as error:
            return {'url': url, 'error': str(error)}

    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
        for result in pool.map(post, URLS):
            print('RESULT:', json.dumps(result, ensure_ascii=False), flush=True)

if __name__ == '__main__':
    main()
