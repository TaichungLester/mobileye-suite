import copy
import http.client
import json
from pathlib import Path
import tempfile
import threading
import unittest
from gyro_diag_server import Server, validate
from gyro_diag_export import export
import csv

def example():
    return {'schema_version':'gyro.diag.v1','mac':'28:84:85:56:8A:EC',
            'test_vehicle':'EAL-3587','boot_id':'0123456789abcdef',
            'gyro':{'frames':1,'valid_frames':1},
            'samples':[[1000,1793000000000,7,'88FF9C00000000',20,2,134,40]]}

class Tests(unittest.TestCase):
    def test_csv(self):
        with tempfile.TemporaryDirectory() as d:
            source=Path(d)/'in.jsonl';dest=Path(d)/'out.csv'
            p=example();source.write_text(json.dumps(p)+'\n'+json.dumps(p)+'\n',encoding='utf-8')
            export(source,dest)
            with dest.open(encoding='utf-8-sig',newline='') as f: rows=list(csv.DictReader(f))
            self.assertEqual(len(rows),1)
            self.assertAlmostEqual(float(rows[0]['x_dps']),.875)
            self.assertEqual(rows[0]['speed_kph'],'40')
            self.assertIn('+08:00',rows[0]['frame_time_taipei'])
    def test_samples(self):
        self.assertEqual(validate(example())['gyro']['frames'],1)
        for edit in [lambda p:p.update(mac='AA:BB:CC:DD:EE:FF'),
                     lambda p:p['samples'][0].__setitem__(3,'00'),
                     lambda p:p['samples'][0].__setitem__(5,300),
                     lambda p:p['samples'][0].__setitem__(0,True)]:
            p=copy.deepcopy(example());edit(p)
            with self.assertRaises(ValueError):validate(p)
        p=example();p['samples']=[];validate(p)
    def test_http(self):
        with tempfile.TemporaryDirectory() as d:
            s=Server(('127.0.0.1',0),'a'*64,d)
            t=threading.Thread(target=s.serve_forever,daemon=True);t.start()
            def request(method,path,body=None,auth=None):
                c=http.client.HTTPConnection('127.0.0.1',s.server_port)
                c.request(method,path,body,{'Authorization':auth} if auth else {})
                r=c.getresponse();status=r.status;r.read();c.close();return status
            try:
                self.assertEqual(request('GET','/'),404)
                self.assertEqual(request('POST','/diagnostics/gyro',json.dumps(example())),401)
                self.assertEqual(request('POST','/diagnostics/gyro',json.dumps(example()),'Bearer '+'a'*64),200)
                p=example();p['mac']='AA:BB:CC:DD:EE:FF'
                self.assertEqual(request('POST','/diagnostics/gyro',json.dumps(p),'Bearer '+'a'*64),400)
                lines=(Path(d)/'gyro.jsonl').read_text().splitlines()
                self.assertEqual(len(lines),1)
                self.assertIn('server_received_time_ms',json.loads(lines[0]))
            finally:
                s.shutdown();s.server_close();t.join()
                for h in s.logger.handlers:h.close()

if __name__=='__main__':unittest.main()
