import copy
import json
import unittest
import test_server as fixture
from server import Store, page
MAC=fixture.MAC

def compact():
    return {'schema_version':'adas.v2','mac':MAC,'message_type':'batch','config_version':13,
            'sample_time_ms':20000,'sample':{'speed_kph':60,'headway_sec':1.2,'estimated_distance_m':20,'fault_bits':0},
            'data':[{'code':'FCW','start_time_ms':10000,'last_seen_time_ms':11000,
                     'end_time_ms':11000,'ongoing':False,'end_reason':'cleared','count':1}]}

class CompactTests(unittest.TestCase):
    setUp=fixture.Tests.setUp
    tearDown=fixture.Tests.tearDown
    post=fixture.Tests.post
    def test_v2_short_event_and_sample(self):
        p=compact();self.assertEqual(self.post(p)[0],200)
        view=self.store.dashboard();r=json.loads(view['events'][0]['body'])
        self.assertEqual(r['start_time_ms'],10000);self.assertEqual(r['_sample_time_ms'],20000)
        self.assertEqual(len(view['samples']),1)
        self.assertIn('最近20筆當下車況取樣',page(self.store).decode())
        self.post(p);self.assertEqual(len(self.store.dashboard()['events']),1)
        self.assertEqual(len(self.store.dashboard()['samples']),1)
        p['sample_time_ms']=30000;self.post(p)
        self.assertEqual(len(self.store.dashboard()['events']),1)
        self.assertEqual(len(self.store.dashboard()['samples']),2)

    def test_v2_empty_and_same_time_codes(self):
        p=compact();r=copy.deepcopy(p['data'][0]);r['code']='PCW';p['data'].append(r)
        self.post(p);self.assertEqual(len(self.store.dashboard()['events']),2)
        p['data']=[];p['sample_time_ms']=40000;self.assertEqual(self.post(p)[0],200)
        self.assertEqual(len(self.store.dashboard()['samples']),2)

    def test_v2_null_not_collapsed(self):
        p=compact();p['sample_time_ms']=None;p['data'][0].update(start_time_ms=None,last_seen_time_ms=None,end_time_ms=None)
        self.post(p);self.post(p)
        self.assertEqual(len(self.store.dashboard()['events']),2)

    def test_v2_atomic_invalid(self):
        p=compact();p['sample']['speed_kph']=-1;self.assertEqual(self.post(p)[0],400)
        self.assertEqual(self.store.dashboard()['events'],[])
        self.assertEqual(self.store.dashboard()['samples'],[])

if __name__=='__main__':unittest.main()
