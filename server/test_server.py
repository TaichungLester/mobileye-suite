import copy
import json
from pathlib import Path
import tempfile
import threading
import unittest
from urllib.request import Request, urlopen
from urllib.error import HTTPError
from server import Server, Store, page, can_status, fault_status, record_description, headway_classification, validate_remote_config

MAC='28:84:85:56:8A:EC'
TOKEN='a'*64

def sample():
    return {'schema_version':'adas.v1','mac':MAC,'message_type':'batch','config_version':1,
      'sent_time_ms':None,'data':[{'event_id':MAC+'-0123456789ABCDEF-1','version':1,
      'code':'FCW','measurement_type':'count','count':1,'time_valid':False,
      'time_source':'server_received_time','start_time_ms':None,'last_seen_time_ms':None,
      'end_time_ms':None,'ongoing':False,'end_reason':'cleared','speed_kph':40,
      'headway_sec':None,'headway_valid':False}]}

class Tests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.store=Store(Path(self.tmp.name)/'adas.sqlite3')
        self.server=Server(('127.0.0.1',0),self.store,'ingest',{'token':TOKEN,'allowed_macs':[MAC]})
        self.thread=threading.Thread(target=self.server.serve_forever,daemon=True);self.thread.start()
        self.base='http://127.0.0.1:'+str(self.server.server_port)

    def tearDown(self):
        self.server.shutdown();self.server.server_close();self.thread.join();self.tmp.cleanup()

    def post(self,payload,path=None):
        raw=json.dumps(payload).encode()
        req=Request(self.base+(path or '/ingest/'+TOKEN),data=raw,headers={'Content-Type':'application/json'})
        try:
            with urlopen(req,timeout=5) as r:return r.status,json.load(r)
        except HTTPError as e:return e.code,json.load(e)

    def test_save_dedup_and_version(self):
        p=sample();self.assertEqual(self.post(p)[0],200)
        first=self.store.dashboard()['events'][0]['first_received_ms']
        self.post(p);p['data'][0]['version']=3;self.post(p)
        p['data'][0]['version']=2;self.post(p)
        s=self.store.dashboard()
        self.assertEqual(len(s['events']),1)
        self.assertEqual(s['events'][0]['version'],3)
        self.assertEqual(s['events'][0]['first_received_ms'],first)
        self.assertEqual(s['counts'][0]['count'],1)
        self.assertEqual(s['devices'][0]['batches'],4)
        self.assertEqual(self.store.latest_receipt()['record_count'],1)

    def test_atomic_bad_batch(self):
        p=sample();bad=copy.deepcopy(p['data'][0]);bad['count']=2;p['data'].append(bad)
        self.assertEqual(self.post(p)[0],400)
        self.assertEqual(self.store.dashboard()['devices'],[])

    def test_secret_mac_schema(self):
        self.assertEqual(self.post(sample(),'/ingest/wrong')[0],403)
        p=sample();p['mac']='AA:BB:CC:DD:EE:FF';self.assertEqual(self.post(p)[0],400)
        p=sample();p['schema_version']='bad';self.assertEqual(self.post(p)[0],400)

    def test_no_public_dashboard(self):
        with self.assertRaises(HTTPError) as e:urlopen(self.base+'/',timeout=5)
        self.assertEqual(e.exception.code,404)
        with self.assertRaises(HTTPError):urlopen(self.base+'/latest.json',timeout=5)

    def test_poll(self):
        p=sample();p['message_type']='config_poll';p['data']=[]
        self.assertEqual(self.post(p),(200,{'ok':True,'receipt_id':1,'received':0}))

    def test_duration_and_html_escape(self):
        p=sample();r=p['data'][0];r['code']='PDZ_FRONT';r['measurement_type']='duration';r.pop('count')
        r['duration_sec']=2.5;r['active_duration_sec']=2.3;r['speed_kph']='<script>alert(1)</script>'
        self.assertEqual(self.post(p)[0],200)
        rendered=page(self.store).decode()
        self.assertNotIn('<script>',rendered)
        self.assertIn('&lt;script&gt;',rendered)
        self.assertIn('2.5 秒',rendered)

    def test_reopen_storage(self):
        self.post(sample());reopened=Store(self.store.path)
        self.assertEqual(reopened.dashboard()['counts'][0]['count'],1)

    def test_minimum_headway_display(self):
        p=sample();r=p['data'][0]
        r.update(headway_valid=True,headway_sec=1.2,min_headway_sec=0.6)
        self.post(p)
        rendered=page(self.store).decode()
        self.assertIn('<th>最小跟車秒數</th>',rendered)
        self.assertIn('<td>0.6</td>',rendered)
        self.assertNotIn('<td>1.2</td>',rendered)
        r.pop('min_headway_sec');r['version']=2
        self.post(p)
        rendered=page(self.store).decode()
        self.assertNotIn('<td>0.6</td>',rendered)
        self.assertNotIn('<td>1.2</td>',rendered)
        self.assertIn('<td>—</td>',rendered)

    def test_vehicle_and_no_count_panels(self):
        p=sample();p['data'][0]['vehicle_no']='ABC-1234';self.post(p)
        rendered=page(self.store).decode()
        self.assertIn('<th>車號 舊版</th>',rendered);self.assertIn('ABC-1234',rendered)
        self.assertNotIn('<h2>警報計次',rendered);self.assertNotIn('<h2>跟車過近統計',rendered)

    def test_remote_config_reply_and_confirm(self):
        cfg={'version':10,'upload_interval_sec':20,'heartbeat_interval_sec':300,
             'headway_threshold_sec':1.4,'vehicle_no':'ABC-1234'}
        self.store.set_remote_config(MAC,cfg)
        self.assertEqual(Store(self.store.path).remote_config(MAC,9),cfg)
        status,reply=self.post(sample());self.assertEqual(status,200);self.assertEqual(reply['config'],cfg)
        p=sample();p.update(message_type='config_poll',data=[])
        self.assertEqual(self.post(p)[1]['config'],cfg)
        p['config_version']=10;self.assertNotIn('config',self.post(p)[1])
        p['config_version']=11;self.assertNotIn('config',self.post(p)[1])
        self.assertIsNone(self.store.remote_config('AA:BB:CC:DD:EE:FF',1))
        with self.assertRaises(ValueError):self.store.set_remote_config(MAC,cfg)

    def test_remote_config_validation(self):
        for cfg in ({'version':True},{'version':1,'vehicle_no':None},
                    {'version':1,'vehicle_no':'字'*11},{'version':1,'vehicle_no':'A\nB'},
                    {'version':1,'headway_threshold_sec':1.25},
                    {'version':1,'upload_interval_sec':4},
                    {'version':1,'primary_url':'https://example.com'}):
            with self.assertRaises(ValueError):validate_remote_config(cfg)
        self.assertEqual(validate_remote_config({'version':1,'vehicle_no':''})['vehicle_no'],'')

    def test_station_intervals_response(self):
        cfg={'version':13,'primary_upload_interval_sec':20,'secondary_upload_interval_sec':60}
        self.store.set_remote_config(MAC,cfg)
        self.assertEqual(self.post(sample())[1]['config'],cfg)
        for bad in ({'version':14,'primary_upload_interval_sec':4},
                    {'version':14,'secondary_upload_interval_sec':3601},
                    {'version':14,'upload_interval_sec':20,'secondary_upload_interval_sec':60}):
            with self.assertRaises(ValueError):validate_remote_config(bad)

    def test_headway_boundaries(self):
        self.assertEqual(headway_classification({'ongoing':False,'active_duration_sec':1.999}), ('短暫跟車過近',False))
        self.assertTrue(headway_classification({'ongoing':False,'active_duration_sec':2})[1])
        self.assertFalse(headway_classification({'ongoing':True,'active_duration_sec':20})[1])
        self.assertFalse(headway_classification({'duration_sec':60,'ongoing':False})[1])

    def test_headway_stats_dedup(self):
        p=sample();r=p['data'][0];r.pop('count')
        r.update(code='HEADWAY_LOW',measurement_type='duration',duration_sec=8,
                 active_duration_sec=1.5,ongoing=False,min_headway_sec=0.6)
        self.post(p)
        self.assertEqual(self.store.dashboard()['headway_counts'][0]['count'],0)
        self.assertIn('短暫跟車過近',page(self.store).decode())
        r['version']=2;r['active_duration_sec']=2;r['ongoing']=True
        self.post(p)
        self.assertEqual(self.store.dashboard()['headway_counts'][0]['count'],0)
        r['version']=3;r['ongoing']=False
        self.post(p);self.post(p)
        self.assertEqual(self.store.dashboard()['headway_counts'][0]['count'],1)
        self.assertIn('2 秒（有效累計）',page(self.store).decode())
        r['version']=2;r['active_duration_sec']=0.5
        self.post(p)
        self.assertEqual(self.store.dashboard()['headway_counts'][0]['count'],1)
        self.assertEqual(len(self.store.dashboard()['events']),1)

    def test_status_descriptions(self):
        self.assertIn('未知', can_status({}))
        self.assertIn('無有效', can_status({'can_valid_mask':0}))
        self.assertIn('五組', can_status({'can_valid_mask':31}))
        self.assertIn('部分', can_status({'can_valid_mask':3}))
        self.assertEqual(fault_status({'fault_bits':9}), '維護／error')
        self.assertEqual(fault_status({'fault_bits':16}), '主機 CAN 資料過期')
        self.assertIn('未回報', fault_status({'fault_bits':0}))
        self.assertEqual(record_description({'code':'VEHICLE_STATE'})[0], '車況快照')

    def test_periodic_dashboard(self):
        p=sample();r=p['data'][0]
        for key in ('measurement_type','count','ongoing','end_reason','end_time_ms'):
            r.pop(key)
        r.update(code='DEVICE_STATUS',speed_kph=None,can_valid_mask=0,fault_bits=16,
                 firmware_version='<b>0.1.3</b>',persistence_errors=2,dropped_event=3)
        self.assertEqual(self.post(p)[0],200)
        rendered=page(self.store).decode()
        for text in ('設備心跳','不等於現在在線','未收到車輛 CAN','<td>—</td>'):
            self.assertIn(text,rendered)
        self.assertNotIn('<td>None</td>',rendered)
        self.assertNotIn('<b>0.1.3</b>',rendered)
        self.assertNotIn('保存錯誤：2',rendered)
        self.assertNotIn('五組 CAN 資料有效',rendered)
        r['version']=2;r['can_valid_mask']=1
        self.post(p)
        self.assertIn('有收到車輛 CAN',page(self.store).decode())
        r['event_id']=MAC+'-0123456789ABCDEF-2';r['code']='VEHICLE_STATE'
        self.post(p)
        self.assertNotIn('VEHICLE_STATE',page(self.store).decode())

if __name__=='__main__':unittest.main()
