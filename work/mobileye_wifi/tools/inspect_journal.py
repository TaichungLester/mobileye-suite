"""Read-only decoder for captured adas.v1 256-byte journal slots."""
import argparse
import json
import struct
import zlib
from pathlib import Path

NAMES = ['HMW','HEADWAY_LOW','FCW','UFCW','LDW_LEFT','LDW_RIGHT','PCW',
         'PCW_LEFT','PCW_RIGHT','PCW_FRONT','PDZ_LEFT','PDZ_RIGHT','PDZ_FRONT','DEVICE_FAULT']
parser = argparse.ArgumentParser()
parser.add_argument('file')
args = parser.parse_args()
data = Path(args.file).read_bytes()
latest = {}
valid = corrupt = 0
for off in range(0,len(data)-255,256):
    d = data[off:off+256]
    if d == b'\xff'*256:
        continue
    magic, crc, seq = struct.unpack_from('<IIQ',d)
    record_end = 184 if magic == 0xAD450102 else 144
    if magic not in (0xAD450101, 0xAD450102) or crc != (zlib.crc32(d[8:32]) ^ zlib.crc32(d[40:record_end])):
        corrupt += 1
        continue
    valid += 1
    flags = d[32]
    if not flags & 4:
        continue
    r = d[40:144]
    boot,start,last,active,epoch,end_epoch = struct.unpack_from('<QQQQqq',r)
    ident,version,cfg = struct.unpack_from('<III',r,48)
    source,threshold,speed,hw,min_hw = struct.unpack_from('<HHHHH',r,60)
    code,reason,closed,speed_valid,hw_valid,time_valid,can_mask,fault = r[70:78]
    row = dict(sequence=seq, event_id=f'{boot:016X}-{ident}', version=version,
               vehicle_no=d[144:177].split(b'\0',1)[0].decode('utf-8',errors='replace') if magic==0xAD450102 else '',
               code=NAMES[code] if code < len(NAMES) else 'VEHICLE_STATE' if code == 64 else 'DEVICE_STATUS',
               source=f'0x{source:03X}', closed=bool(closed), reason=reason,
               start_uptime_ms=start,last_uptime_ms=last,
               duration_sec=(last-start)/1000, active_duration_sec=active/1000,
               start_epoch_ms=epoch if time_valid else None,
               speed_kph=speed if speed_valid else None,
               headway_sec=hw/10 if hw_valid else None,
               threshold_sec=threshold/10 if threshold else None,
               can_valid_mask=can_mask, pending_primary=bool(flags&1), pending_secondary=bool(flags&2))
    key = (boot,ident)
    if key not in latest or latest[key]['sequence'] < seq:
        latest[key] = row
print(f'CRC-valid slots={valid}, corrupt/torn={corrupt}, latest live records={len(latest)}')
for row in sorted(latest.values(),key=lambda x:x['sequence']):
    if row['code'] not in ('VEHICLE_STATE','DEVICE_STATUS'):
        print(json.dumps(row))
states = [r for r in latest.values() if r['code']=='VEHICLE_STATE']
print('Latest vehicle states:')
for row in sorted(states,key=lambda x:x['sequence'])[-3:]:
    print(json.dumps(row))
