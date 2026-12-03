"""Export private gyro JSONL receipts to timestamped CSV for turn correlation."""
import argparse
import csv
import datetime as dt
import json
from pathlib import Path

def export(source, output):
    seen=set()
    with Path(source).open(encoding='utf-8') as src, Path(output).open('w',encoding='utf-8-sig',newline='') as dst:
        w=csv.writer(dst)
        w.writerow(['mac','boot_id','frame_time_taipei','frame_time_ms','uptime_ms','raw_hex','gyro_available','x_valid','x_dps','car_age_ms','speed_valid','speed_kph','left_signal_raw','right_signal_raw','car_byte1'])
        for line in src:
            p=json.loads(line)
            for mono,epoch,dlc,raw,age,b0,b1,speed in p['samples']:
                key=(p['mac'],p['boot_id'],mono,raw)
                if key in seen:continue
                seen.add(key)
                d=bytes.fromhex(raw);available=bool(d and d[0]&128)
                x=int.from_bytes(d[1:3],'big',signed=True) if dlc>=3 else -32768
                valid=dlc>=7 and available and x!=-32768
                speed_ok=age<=1500 and bool(b1&128) and speed!=255
                t=dt.datetime.fromtimestamp(epoch/1000,dt.timezone(dt.timedelta(hours=8))).isoformat(timespec='milliseconds') if epoch else ''
                w.writerow([p['mac'],p['boot_id'],t,epoch,mono,raw,available,valid,x*-.00875 if valid else '',age,speed_ok,speed if speed_ok else '',bool(b0&2),bool(b0&4),b1])

if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('jsonl');a.add_argument('csv');args=a.parse_args();export(args.jsonl,args.csv)
