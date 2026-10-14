"""Small ADAS bench server for Python 3.10+, no external dependencies.

Only the ingestion port should be published by an HTTPS tunnel. The dashboard
is a separate loopback service. This is a test receiver, not a production stack.
"""
import argparse
import contextlib
import datetime as dt
import hashlib
import hmac
import html
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import math
import re
import secrets
import sqlite3
import threading
from pathlib import Path
from urllib.parse import urlsplit

VERSION = '0.2.1-ota-host'
HEADWAY_MIN_ACTIVE_SEC = 2.0
MAX_BYTES = 256 * 1024
MAC_RE = re.compile(r'^[0-9A-F]{2}(?::[0-9A-F]{2}){5}$')
COUNT_CODES = {'FCW', 'UFCW', 'LDW_LEFT', 'LDW_RIGHT', 'PCW',
               'PCW_LEFT', 'PCW_RIGHT', 'PCW_FRONT'}
DURATION_CODES = {'HMW', 'HEADWAY_LOW', 'PDZ_LEFT', 'PDZ_RIGHT', 'PDZ_FRONT', 'DEVICE_FAULT'}
CODES = COUNT_CODES | DURATION_CODES | {'VEHICLE_STATE', 'DEVICE_STATUS'}

def now_ms():
    return int(dt.datetime.now(dt.timezone.utc).timestamp() * 1000)

def display_time(value):
    if value is None:
        return '未校時'
    try:
        zone = dt.timezone(dt.timedelta(hours=8))
        return dt.datetime.fromtimestamp(value / 1000, zone).strftime('%Y-%m-%d %H:%M:%S')
    except (ValueError, OverflowError, TypeError, OSError):
        return '時間無效'

def integer(value, minimum=0):
    return type(value) is int and value >= minimum

def headway_classification(body):
    active = body.get('active_duration_sec')
    if type(active) not in (int, float) or not math.isfinite(active) or active < 0:
        return '有效時間未知', False
    if body.get('ongoing') is not False:
        return ('達2秒門檻，待結束' if active >= HEADWAY_MIN_ACTIVE_SEC else '未達2秒，觀察中'), False
    if active < HEADWAY_MIN_ACTIVE_SEC:
        return '短暫跟車過近', False
    return '跟車過近（納入統計）', True

def validate_remote_config(config):
    allowed = {'version','upload_interval_sec','primary_upload_interval_sec','secondary_upload_interval_sec','heartbeat_interval_sec','headway_threshold_sec','vehicle_no'}
    if not isinstance(config,dict) or set(config)-allowed or not integer(config.get('version'),1) or config['version'] > 4294967295:
        raise ValueError('invalid remote config keys or version')
    if 'upload_interval_sec' in config and ('primary_upload_interval_sec' in config or 'secondary_upload_interval_sec' in config):
        raise ValueError('legacy and station-specific intervals must not be mixed')
    for key,minimum in (('upload_interval_sec',5),('primary_upload_interval_sec',5),('secondary_upload_interval_sec',5),('heartbeat_interval_sec',30)):
        if key in config and (not integer(config[key],minimum) or config[key]>3600):
            raise ValueError('invalid interval')
    if 'headway_threshold_sec' in config:
        v=config['headway_threshold_sec']
        if type(v) not in (int,float) or not math.isfinite(v) or not .1<=v<=9.9 or abs(v*10-round(v*10))>.0001:
            raise ValueError('invalid headway threshold')
    if 'vehicle_no' in config:
        v=config['vehicle_no']
        if not isinstance(v,str) or len(v.encode('utf-8'))>32 or any(ord(c)<32 or ord(c)==127 for c in v):
            raise ValueError('invalid vehicle number')
    return config

def validate(payload, allowed):
    if isinstance(payload,dict) and payload.get('schema_version')=='adas.v2':
        return validate_compact(payload,allowed)
    if not isinstance(payload, dict) or payload.get('schema_version') != 'adas.v1':
        raise ValueError('schema_version must be adas.v1')
    mac = payload.get('mac')
    if not isinstance(mac, str) or not MAC_RE.fullmatch(mac) or mac not in allowed:
        raise ValueError('MAC not allowed')
    kind, records = payload.get('message_type'), payload.get('data')
    if kind not in ('batch', 'config_poll') or not isinstance(records, list) or len(records) > 16:
        raise ValueError('invalid message_type or batch size')
    if kind == 'config_poll' and records:
        raise ValueError('config_poll must have empty data')
    if not integer(payload.get('config_version'), 1):
        raise ValueError('invalid config_version')
    for r in records:
        if not isinstance(r, dict):
            raise ValueError('record must be an object')
        ident = r.get('event_id')
        if (not isinstance(ident, str) or len(ident) > 120 or
                not ident.startswith(mac + '-') or not re.fullmatch(r'[A-Z0-9:-]+', ident)):
            raise ValueError('invalid event_id')
        if not integer(r.get('version'), 1) or r.get('code') not in CODES:
            raise ValueError('invalid event version or code')
        if type(r.get('time_valid')) is not bool:
            raise ValueError('time_valid must be boolean')
        for key in ('start_time_ms', 'last_seen_time_ms', 'end_time_ms'):
            v = r.get(key)
            if v is not None and not integer(v):
                raise ValueError('invalid timestamp')
        if r['code'] in COUNT_CODES:
            if r.get('measurement_type') != 'count' or type(r.get('count')) is not int or r['count'] != 1:
                raise ValueError('count event must have count=1')
            if 'duration_sec' in r or 'active_duration_sec' in r:
                raise ValueError('count event must omit duration')
        if r['code'] in DURATION_CODES:
            if r.get('measurement_type') != 'duration':
                raise ValueError('invalid measurement_type')
            for key in ('duration_sec', 'active_duration_sec'):
                v = r.get(key)
                if type(v) not in (int, float) or not math.isfinite(v) or v < 0:
                    raise ValueError('invalid duration')
    return mac, kind, records

def validate_compact(payload, allowed):
    mac=payload.get('mac');records=payload.get('data');sample=payload.get('sample')
    if not isinstance(mac,str) or not MAC_RE.fullmatch(mac) or mac not in allowed:
        raise ValueError('MAC not allowed')
    if payload.get('message_type')!='batch' or not isinstance(records,list) or len(records)>16 or not integer(payload.get('config_version'),1):
        raise ValueError('invalid compact batch')
    t=payload.get('sample_time_ms')
    if t is not None and not integer(t,1):raise ValueError('invalid sample time')
    if not isinstance(sample,dict):raise ValueError('sample required')
    for key in ('speed_kph','headway_sec','estimated_distance_m'):
        if key not in sample:raise ValueError('missing sample value')
        v=sample[key]
        if v is not None and (type(v) not in (int,float) or not math.isfinite(v) or v<0):raise ValueError('invalid sample value')
    if not integer(sample.get('fault_bits')):raise ValueError('invalid fault bits')
    for r in records:
        if not isinstance(r,dict) or r.get('code') not in CODES-{'VEHICLE_STATE'}:raise ValueError('invalid code')
        for key in ('start_time_ms','last_seen_time_ms','end_time_ms'):
            v=r.get(key)
            if v is not None and not integer(v,1):raise ValueError('invalid event time')
        if 'start_time_ms' not in r:raise ValueError('missing event time')
        if r['code']=='DEVICE_STATUS':
            if type(r.get('can_received')) is not bool:raise ValueError('invalid CAN status')
            continue
        if type(r.get('ongoing')) is not bool:raise ValueError('ongoing required')
        if r['code'] in COUNT_CODES and (type(r.get('count')) is not int or r['count']!=1):raise ValueError('invalid count')
        if r['code'] in DURATION_CODES:
            for key in ('duration_sec','active_duration_sec'):
                v=r.get(key)
                if type(v) not in (int,float) or not math.isfinite(v) or v<0:raise ValueError('invalid duration')
    return mac,'batch',records

class Store:
    def __init__(self, path):
        self.path = str(path)
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        with self.connection() as c:
            c.execute('PRAGMA journal_mode=WAL')
            c.executescript('''
              CREATE TABLE IF NOT EXISTS receipts (
                id INTEGER PRIMARY KEY, received_ms INTEGER NOT NULL,
                mac TEXT NOT NULL, kind TEXT NOT NULL, record_count INTEGER NOT NULL,
                payload TEXT NOT NULL);
              CREATE TABLE IF NOT EXISTS events (
                mac TEXT NOT NULL, event_id TEXT NOT NULL, version INTEGER NOT NULL,
                code TEXT NOT NULL, first_received_ms INTEGER NOT NULL,
                updated_ms INTEGER NOT NULL, body TEXT NOT NULL,
                PRIMARY KEY(mac,event_id));
              CREATE INDEX IF NOT EXISTS receipt_mac_time ON receipts(mac,received_ms);
              CREATE TABLE IF NOT EXISTS remote_settings (
                mac TEXT PRIMARY KEY, version INTEGER NOT NULL, body TEXT NOT NULL);
              CREATE TABLE IF NOT EXISTS samples (
                mac TEXT NOT NULL, sample_key TEXT NOT NULL, received_ms INTEGER NOT NULL,
                sample_time_ms INTEGER, body TEXT NOT NULL, PRIMARY KEY(mac,sample_key));
            ''')

    @contextlib.contextmanager
    def connection(self):
        c = sqlite3.connect(self.path, timeout=10)
        c.row_factory = sqlite3.Row
        c.execute('PRAGMA synchronous=FULL')
        try:
            with c:
                yield c
        finally:
            c.close()

    def receive(self, payload, raw, allowed):
        mac, kind, records = validate(payload, allowed)
        received = now_ms()
        with self.connection() as c:
            result = c.execute('INSERT INTO receipts(received_ms,mac,kind,record_count,payload) VALUES(?,?,?,?,?)',
                               (received, mac, kind, len(records), raw))
            ident = result.lastrowid
            compact=payload.get('schema_version')=='adas.v2'
            if compact:
                t=payload.get('sample_time_ms');key=str(t) if t is not None else 'receipt-'+str(ident)
                c.execute('INSERT OR IGNORE INTO samples VALUES(?,?,?,?,?)',
                          (mac,key,received,t,json.dumps(payload['sample'],allow_nan=False)))
            for index,raw_record in enumerate(records):
                r=dict(raw_record)
                if compact:
                    start=r.get('start_time_ms')
                    # Unknown event time cannot be reliably merged without an ID.
                    r['event_id']=mac+'-V2-'+r['code']+'-'+(str(start) if start is not None else 'R'+str(ident)+'-'+str(index))
                    r['version']=payload.get('sample_time_ms') or received
                    r['time_valid']=start is not None
                    r['measurement_type']='count' if r['code'] in COUNT_CODES else 'duration' if r['code'] in DURATION_CODES else None
                    r['_sample_time_ms']=payload.get('sample_time_ms');r['_sample']=payload['sample']
                c.execute('''INSERT INTO events VALUES(?,?,?,?,?,?,?)
                  ON CONFLICT(mac,event_id) DO UPDATE SET version=excluded.version,
                  code=excluded.code,updated_ms=excluded.updated_ms,body=excluded.body
                  WHERE excluded.version > events.version''',
                  (mac, r['event_id'], r['version'], r['code'], received, received,
                   json.dumps(r, ensure_ascii=False, allow_nan=False)))
        # The transaction has committed before the caller returns HTTP 200.
        return {'ok': True, 'receipt_id': ident, 'received': len(records)}

    def dashboard(self):
        with self.connection() as c:
            devices = [dict(r) for r in c.execute('''SELECT mac,MAX(received_ms) last_ms,
                COUNT(*) batches,SUM(record_count) records FROM receipts GROUP BY mac''')]
            events = [dict(r) for r in c.execute("SELECT * FROM events WHERE code != 'VEHICLE_STATE' ORDER BY updated_ms DESC,event_id LIMIT 100")]
            counts = [dict(r) for r in c.execute('''SELECT mac,code,COUNT(*) count FROM events
                WHERE code IN ('FCW','UFCW','LDW_LEFT','LDW_RIGHT','PCW',
                'PCW_LEFT','PCW_RIGHT','PCW_FRONT') GROUP BY mac,code''')]
            headway = {}
            for row in c.execute("SELECT mac,body FROM events WHERE code='HEADWAY_LOW'"):
                total = headway.setdefault(row['mac'], {'mac':row['mac'], 'count':0})
                if headway_classification(json.loads(row['body']))[1]:
                    total['count'] += 1
            samples=[dict(r) for r in c.execute('SELECT * FROM samples ORDER BY received_ms DESC LIMIT 20')]
        return {'devices': devices, 'counts': counts, 'events': events,
                'headway_counts': list(headway.values()),'samples':samples}

    def latest_receipt(self):
        with self.connection() as c:
            r = c.execute('SELECT * FROM receipts ORDER BY id DESC LIMIT 1').fetchone()
            return dict(r) if r else None

    def set_remote_config(self, mac, config):
        validate_remote_config(config)
        with self.connection() as c:
            old=c.execute('SELECT version FROM remote_settings WHERE mac=?',(mac,)).fetchone()
            if old and config['version']<=old['version']:
                raise ValueError('new version must exceed the stored remote version')
            c.execute('INSERT OR REPLACE INTO remote_settings VALUES(?,?,?)',
                      (mac,config['version'],json.dumps(config,ensure_ascii=False,allow_nan=False)))

    def remote_config(self, mac, device_version):
        with self.connection() as c:
            row=c.execute('SELECT version,body FROM remote_settings WHERE mac=?',(mac,)).fetchone()
        return json.loads(row['body']) if row and row['version']>device_version else None

def can_status(body):
    mask = body.get('can_valid_mask')
    if type(mask) is not int or not 0 <= mask <= 31:
        return 'CAN 狀態未知'
    if mask == 0:
        return 'CAN 無有效資料（最近1.5秒）'
    ids = ('700', '760', '610', '620', '630')
    valid = '/'.join('0x'+ident for i, ident in enumerate(ids) if mask & (1 << i))
    return ('五組 CAN 資料有效' if mask == 31 else '部分 CAN 資料有效') + '：' + valid

def fault_status(body):
    bits = body.get('fault_bits')
    if type(bits) is not int or not 0 <= bits <= 31:
        return '主機狀態未知'
    if bits == 0:
        return '未回報主機異常'
    names = ('維護', 'fail-safe', '遮蔽', 'error', '主機 CAN 資料過期')
    return '／'.join(name for i, name in enumerate(names) if bits & (1 << i))

def record_description(body):
    code = body.get('code')
    if code == 'VEHICLE_STATE':
        return '車況快照', '車況取樣（非區間平均）', fault_status(body)
    if code == 'DEVICE_STATUS':
        details = [fault_status(body)]
        for key, label in (('firmware_version', '韌體'), ('config_version', '設定版本'),
                           ('start_uptime_ms', '取樣時運行毫秒'),
                           ('dropped_heartbeat', '淘汰心跳'), ('dropped_state', '淘汰車況'),
                           ('dropped_event', '淘汰事件記錄'), ('persistence_errors', '保存錯誤'),
                           ('upload_interval_sec', '上傳週期秒'),
                           ('heartbeat_interval_sec', '心跳週期秒')):
            value = body.get(key)
            if value is not None:
                details.append(label+'：'+str(value))
        return '轉譯器心跳／運作狀態', '心跳收到（不代表目前在線）', '；'.join(details)
    return '警報事件', ('持續中' if body.get('ongoing') else
                         ('已結束' if 'ongoing' in body else '狀態未知')), fault_status(body)

def page(store):
    snapshot = store.dashboard()
    esc = lambda v: html.escape('—' if v is None else str(v), quote=True)
    devices = ''.join('<tr>' + ''.join('<td>'+esc(v)+'</td>' for v in
        (r['mac'], display_time(r['last_ms']), r['batches'], r['records'])) + '</tr>'
        for r in snapshot['devices'])
    counts = ''.join('<tr><td>'+esc(r['mac'])+'</td><td>'+esc(r['code'])+'</td><td>'+str(r['count'])+'</td></tr>'
                     for r in snapshot['counts'])
    headway_counts = ''.join('<tr><td>'+esc(r['mac'])+'</td><td>'+str(r['count'])+'</td></tr>'
                            for r in snapshot['headway_counts'])
    rows = []
    sample_rows=[]
    for r in snapshot['samples']:
        body=json.loads(r['body'])
        values=(r['mac'],display_time(r['sample_time_ms']),body.get('speed_kph'),body.get('headway_sec'),body.get('estimated_distance_m'),body.get('fault_bits'))
        sample_rows.append('<tr>'+''.join('<td>'+esc(v)+'</td>' for v in values)+'</tr>')
    for r in snapshot['events']:
        body = json.loads(r['body'])
        occurred = body.get('start_time_ms') if body.get('time_valid') else r['first_received_ms']
        origin = '設備' if body.get('time_valid') else '首次收件'
        value = '1 次' if body.get('measurement_type') == 'count' else (
            str(body.get('duration_sec'))+' 秒' if body.get('measurement_type') == 'duration' else '—')
        if r['code'] == 'DEVICE_STATUS':
            name = '設備心跳'
            mask = body.get('can_valid_mask')
            status = ('有收到車輛 CAN' if body['can_received'] else '未收到車輛 CAN') if type(body.get('can_received')) is bool else (('有收到車輛 CAN' if mask else '未收到車輛 CAN') if type(mask) is int and 0 <= mask <= 31 else 'CAN 狀態未知')
        else:
            name = '警報事件'
            status = '持續中' if body.get('ongoing') else ('已結束' if 'ongoing' in body else '狀態未知')
            if r['code'] == 'HEADWAY_LOW':
                name = headway_classification(body)[0]
                active = body.get('active_duration_sec')
                value = str(active)+' 秒（有效累計）' if type(active) in (int, float) else '—'
        values = (r['mac'], body.get('vehicle_no') or None, r['code'], name, display_time(occurred)+' '+origin,
                  display_time(body['_sample_time_ms']) if '_sample_time_ms' in body else '—',value, status,
                  body.get('_sample',{}).get('speed_kph',body.get('speed_kph')) if r['code'] != 'DEVICE_STATUS' else None,
                  body.get('min_headway_sec') if r['code'] != 'DEVICE_STATUS' else None,
                  r['version'] if '_sample' not in body else '—', r['event_id'] if '_sample' not in body else '—')
        rows.append('<tr>'+''.join('<td>'+esc(v)+'</td>' for v in values)+'</tr>')
    return ('''<!doctype html><html lang="zh-Hant"><meta charset="utf-8">
      <meta name="viewport" content="width=device-width,initial-scale=1">
      <meta http-equiv="refresh" content="20"><title>ADAS 接收測試</title>
      <style>body{font:16px system-ui;margin:24px;color:#17212b}table{border-collapse:collapse;
      width:100%;margin:16px 0}td,th{padding:9px;border:1px solid #ccc;text-align:left;
      overflow-wrap:anywhere}th{background:#e9eef4}small{color:#555}</style>
      <h1>ADAS 接收測試</h1><p>每20秒更新。日期顯示為臺灣時間。
      — 表示無有效資料或不適用，不是零。沒有另行改動設備設定。</p>
      <h2>設備最後收件</h2><table><tr><th>MAC</th><th>最後收件</th><th>批次含重送</th>
      <th>原始筆數含版本與重送</th></tr>'''+devices+'''</table>
      <h2>最近20筆當下車況取樣</h2><p>車距為估算值；空值不是零。取樣時間與警報開始時間分開。</p>
      <table><tr><th>MAC</th><th>取樣時間</th><th>km/h</th><th>跟車秒數</th><th>估算距離 m</th><th>故障碼</th></tr>'''+''.join(sample_rows)+'''</table>
      <h2>最近100筆警報與設備心跳</h2>
      <p>心跳只顯示取樣前1.5秒內是否收到任一指定車輛 CAN ID。
      離線資料可能補傳，收到心跳不等於現在在線。</p>
      <table><tr><th>MAC</th><th>車號 舊版</th><th>代碼</th><th>資料說明</th><th>事件開始／心跳時間</th><th>取樣時間 新版</th>
      <th>次數或時間</th><th>狀態</th><th>取樣 km/h 新版</th><th>最小跟車秒數</th>
      <th>版本</th><th>ID</th></tr>'''+
      ''.join(rows)+'''</table><p><a href="/latest.json">最後一批原始JSON</a></p>
      <small>測試接收器0.2.0；v2未校時事件無ID，無法可靠去重；取樣車速不是警報開始時車速。</small></html>''').encode('utf-8')

class Handler(BaseHTTPRequestHandler):
    server_version = 'ADASReceiver/'+VERSION
    def log_message(self, *_):
        pass  # The secret path must not enter access logs.

    def setup(self):
        super().setup()
        self.connection.settimeout(10)

    def answer(self, status, body, content_type='application/json; charset=utf-8'):
        if not isinstance(body, bytes):
            body = json.dumps(body, ensure_ascii=False, allow_nan=False).encode('utf-8')
        self.send_response(status)
        self.send_header('Content-Type', content_type)
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Cache-Control', 'no-store')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.send_header('Connection', 'close')
        if content_type.startswith('text/html'):
            self.send_header('Content-Security-Policy', "default-src 'none'; style-src 'unsafe-inline'; frame-ancestors 'none'")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        path = urlsplit(self.path).path
        if self.server.role == 'ingest':
            if path.startswith('/firmware/'):
                name=path.removeprefix('/firmware/')
                directory=self.server.firmware_dir
                if directory is None or not re.fullmatch(r'mobileye_wifi_\d{1,4}\.\d{1,4}\.\d{1,4}\.bin',name):
                    self.answer(404, {'error':'not found'});return
                target=directory/name
                try:
                    if target.is_symlink() or target.resolve().parent!=directory or not target.is_file():
                        self.answer(404, {'error':'not found'});return
                    size=target.stat().st_size
                    if not 288<=size<=3145728:
                        self.answer(404, {'error':'not found'});return
                    with target.open('rb') as f: image=f.read(3145729)
                    if len(image)!=size or image[0]!=0xe9 or image[12:14]!=b'\x09\x00' or image[23]!=1 or image[80:112].split(b'\0',1)[0]!=b'mobileye_wifi':
                        self.answer(404, {'error':'not found'});return
                except OSError:
                    self.answer(404, {'error':'not found'});return
                self.answer(200,image,'application/octet-stream')
            elif path == '/health':
                self.answer(200, {'ok':True, 'server_version':VERSION})
            else:
                self.answer(404, {'error':'not found'})
        elif path == '/':
            self.answer(200, page(self.server.store), 'text/html; charset=utf-8')
        elif path == '/latest.json':
            r = self.server.store.latest_receipt()
            self.answer(200, json.loads(r['payload']) if r else {'data':[]})
        else:
            self.answer(404, {'error':'not found'})

    def do_POST(self):
        if self.server.role != 'ingest':
            self.answer(405, {'error':'POST disabled'});return
        # Hash first to give compare_digest uniform-length byte strings.
        incoming = hashlib.sha256(self.path.encode('utf-8')).digest()
        expected = hashlib.sha256(('/ingest/'+self.server.token).encode('utf-8')).digest()
        if not hmac.compare_digest(incoming, expected):
            self.answer(403, {'error':'forbidden'});return
        if self.headers.get('Transfer-Encoding'):
            self.answer(400, {'error':'chunked requests not supported'});return
        if self.headers.get('Content-Type','').split(';')[0].strip().lower() != 'application/json':
            self.answer(415, {'error':'application/json required'});return
        try:
            length = int(self.headers.get('Content-Length','-1'))
            if length < 0:
                self.answer(411, {'error':'Content-Length required'});return
            if not 0 < length <= MAX_BYTES:
                self.answer(413, {'error':'body too large or empty'});return
            data = self.rfile.read(length)
            if len(data) != length:
                raise ValueError('incomplete request')
            raw = data.decode('utf-8')
            def reject_constant(_):
                raise ValueError('non-finite JSON number')
            payload = json.loads(raw, parse_constant=reject_constant)
            result = self.server.store.receive(payload, raw, self.server.allowed)
        except (ValueError, UnicodeError):
            self.answer(400, {'error':'invalid adas.v1 payload'});return
        except sqlite3.Error:
            self.answer(503, {'error':'storage unavailable'});return
        config=self.server.store.remote_config(payload['mac'],payload['config_version'])
        if config is not None:
            result['config']=config
        self.answer(200, result)
        print('Saved receipt=%s MAC=%s records=%s' %
              (result['receipt_id'], payload['mac'], result['received']), flush=True)

class Server(ThreadingHTTPServer):
    daemon_threads = True
    def __init__(self, address, store, role, config, firmware_dir=None):
        super().__init__(address, Handler)
        self.store, self.role = store, role
        self.token, self.allowed = config['token'], set(config['allowed_macs'])
        self.firmware_dir=Path(firmware_dir).resolve() if firmware_dir is not None else None

def load_config(path):
    c = json.loads(path.read_text(encoding='utf-8'))
    if not re.fullmatch(r'[0-9a-f]{64}', c.get('token','')):
        raise ValueError('invalid token')
    if not c.get('allowed_macs') or not all(MAC_RE.fullmatch(m) for m in c['allowed_macs']):
        raise ValueError('invalid MAC list')
    return c

def main():
    p=argparse.ArgumentParser()
    p.add_argument('--data-dir',type=Path,default=Path(__file__).parent/'data')
    p.add_argument('--init',action='store_true')
    p.add_argument('--mac',default='28:84:85:56:8A:EC')
    p.add_argument('--show-ingest-path',action='store_true')
    p.add_argument('--set-remote-config',type=Path,help='Local-only JSON file containing {config:{...}}')
    p.add_argument('--ingest-port',type=int,default=18080)
    p.add_argument('--dashboard-port',type=int,default=18081)
    p.add_argument('--firmware-dir',type=Path,help='Optional dedicated public directory for Mobileye .bin downloads only')
    a=p.parse_args();config_path=a.data_dir/'config.json'
    if a.init:
        if not MAC_RE.fullmatch(a.mac):p.error('invalid uppercase MAC')
        a.data_dir.mkdir(parents=True,exist_ok=True)
        try:
            with config_path.open('x',encoding='utf-8') as f:
                json.dump({'token':secrets.token_hex(32),'allowed_macs':[a.mac]},f,indent=2)
            config_path.chmod(0o600)
        except FileExistsError:
            print('Existing config retained; token was not changed.')
        print('Initialized. Keep data/config.json private.');return
    if not config_path.exists():p.error('run --init first')
    config=load_config(config_path)
    if a.show_ingest_path:
        print('/ingest/'+config['token']);return
    store=Store(a.data_dir/'adas.sqlite3')
    if a.set_remote_config:
        if a.mac not in config['allowed_macs']:p.error('MAC not allowed')
        try:
            envelope=json.loads(a.set_remote_config.read_text(encoding='utf-8-sig'))
            if not isinstance(envelope,dict) or set(envelope)!={'config'}:raise ValueError('expected {config:{...}}')
            store.set_remote_config(a.mac,envelope['config'])
        except (OSError,ValueError) as err:p.error(str(err))
        print('Remote config saved for MAC %s version %s. Only newer settings are returned.' % (a.mac,envelope['config']['version']));return
    with contextlib.ExitStack() as stack:
        servers=[]
        for role,port in [('ingest',a.ingest_port),('dashboard',a.dashboard_port)]:
            server=Server(('127.0.0.1',port),store,role,config,a.firmware_dir)
            stack.callback(server.server_close);servers.append(server)
            threading.Thread(target=server.serve_forever,daemon=True).start()
        print('Ingest localhost:%s; local-only dashboard http://localhost:%s' %
              (a.ingest_port,a.dashboard_port),flush=True)
        print('Publish ONLY the ingestion port. Ctrl+C stops this test server.',flush=True)
        try:
            threading.Event().wait()
        except KeyboardInterrupt:
            for s in servers:s.shutdown()

if __name__=='__main__':main()
