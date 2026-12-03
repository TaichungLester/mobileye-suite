"""Dedicated loopback receiver for the EAL-3587 gyro diagnostic firmware.

Keep the token/config and JSONL files private. Publish only /diagnostics/gyro
through the existing HTTPS Funnel. No remote OTA control or configuration.
"""
import argparse
import datetime as dt
import hmac
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import logging
from logging.handlers import RotatingFileHandler
from pathlib import Path
import re
import threading

MAC = '28:84:85:56:8A:EC'
PATH = '/diagnostics/gyro'
MAX_BYTES = 65536

def validate(p):
    if not isinstance(p, dict) or p.get('schema_version') != 'gyro.diag.v1' or p.get('mac') != MAC:
        raise ValueError('schema or MAC')
    if p.get('test_vehicle') != 'EAL-3587' or not re.fullmatch(r'[0-9a-f]{16}', str(p.get('boot_id', ''))):
        raise ValueError('identity')
    g = p.get('gyro')
    if not isinstance(g, dict) or type(g.get('frames')) is not int or g['frames'] < 0:
        raise ValueError('gyro stats')
    rows = p.get('samples')
    if not isinstance(rows, list) or len(rows) > 384:
        raise ValueError('sample count')
    for r in rows:
        if not isinstance(r, list) or len(r) != 8:
            raise ValueError('sample shape')
        if type(r[0]) is not int or r[0] < 0 or (r[1] is not None and (type(r[1]) is not int or r[1] <= 0)):
            raise ValueError('sample time')
        if type(r[2]) is not int or not 0 <= r[2] <= 8 or not isinstance(r[3], str) or not re.fullmatch(r'[0-9A-F]{0,16}', r[3]) or len(r[3]) != r[2] * 2:
            raise ValueError('raw frame')
        if type(r[4]) is not int or not 0 <= r[4] <= 4294967295 or any(type(v) is not int or not 0 <= v <= 255 for v in r[5:]):
            raise ValueError('car frame')
    return p

class Server(ThreadingHTTPServer):
    daemon_threads = True
    def __init__(self, address, token, directory):
        if not re.fullmatch(r'[0-9a-f]{64}', token):
            raise ValueError('token must be 64 lowercase hex characters')
        super().__init__(address, Handler)
        self.token = token
        self.directory = Path(directory)
        self.directory.mkdir(parents=True, exist_ok=True)
        self.lock = threading.Lock()
        self.logger = logging.Logger('gyro-receipts')
        out = RotatingFileHandler(self.directory / 'gyro.jsonl', maxBytes=5*1024*1024, backupCount=10, encoding='utf-8')
        out.setFormatter(logging.Formatter('%(message)s'))
        self.logger.addHandler(out)

class Handler(BaseHTTPRequestHandler):
    def setup(self):
        super().setup()
        self.connection.settimeout(10)
    def log_message(self, *args):
        pass
    def answer(self, status, value):
        body = json.dumps(value, ensure_ascii=False).encode()
        self.send_response(status)
        self.send_header('Content-Type', 'application/json; charset=utf-8')
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(body)
    def do_GET(self):
        # No public dashboard, raw data or token disclosure.
        self.answer(404, {'error': 'not found'})
    def do_POST(self):
        if self.path not in (PATH, PATH + '/'):
            self.answer(404, {'error': 'not found'}); return
        auth = self.headers.get('Authorization', '')
        if not hmac.compare_digest(auth.encode(), ('Bearer ' + self.server.token).encode()):
            self.answer(401, {'error': 'unauthorized'}); return
        try:
            if self.headers.get('Transfer-Encoding'):
                raise ValueError('transfer encoding')
            length = int(self.headers.get('Content-Length', '-1'))
            if not 1 <= length <= MAX_BYTES:
                self.answer(413, {'error': 'size'}); return
            raw = self.rfile.read(length)
            if len(raw) != length:
                raise ValueError('incomplete body')
            p = validate(json.loads(raw.decode('utf-8'), parse_constant=lambda _: (_ for _ in ()).throw(ValueError('non-finite'))))
        except (ValueError, UnicodeError, TimeoutError):
            self.answer(400, {'error': 'invalid diagnostic payload'}); return
        p['server_received_time_ms'] = int(dt.datetime.now(dt.timezone.utc).timestamp()*1000)
        # Receipt time is separate from frame timestamps; never overwrite them.
        with self.server.lock:
            self.server.logger.info(json.dumps(p, ensure_ascii=False, separators=(',', ':')))
        self.answer(200, {'ok': True})

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--config', type=Path, required=True)
    parser.add_argument('--port', type=int, default=18082)
    parser.add_argument('--data-dir', type=Path, default=Path('gyro-data'))
    a = parser.parse_args()
    config = json.loads(a.config.read_text(encoding='utf-8'))
    server = Server(('127.0.0.1', a.port), config['token'], a.data_dir)
    print(f'GYRO receiver on localhost:{a.port}; EAL-3587 only; keep config/data private', flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        for h in server.logger.handlers: h.close()

if __name__ == '__main__': main()
