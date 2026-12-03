import tempfile
import threading
import unittest
from pathlib import Path
from urllib.request import urlopen
from urllib.error import HTTPError
from server import Server, Store

class FirmwareHostTests(unittest.TestCase):
    def test_exact_binary_and_no_other_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);firmware=root/'firmware';firmware.mkdir()
            image=bytearray(1024);image[0]=0xe9;image[12]=9;image[23]=1
            image[80:93]=b'mobileye_wifi'
            (firmware/'mobileye_wifi_0.5.1.bin').write_bytes(image)
            (firmware/'config.json').write_text('private')
            (firmware/'mobileye_wifi_0.5.2.bin').write_bytes(b'not firmware')
            server=Server(('127.0.0.1',0),Store(root/'test.sqlite3'),'ingest',
                          {'token':'a'*64,'allowed_macs':['28:84:85:56:8A:EC']},firmware)
            thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
            base='http://127.0.0.1:'+str(server.server_port)
            try:
                with urlopen(base+'/firmware/mobileye_wifi_0.5.1.bin') as r:
                    self.assertEqual(r.status,200)
                    self.assertEqual(int(r.headers['Content-Length']),len(image))
                    self.assertEqual(r.headers['Content-Type'],'application/octet-stream')
                    self.assertIsNone(r.headers.get('Transfer-Encoding'))
                    self.assertEqual(r.read(),image)
                for path in ['/','/firmware/','/firmware/config.json','/firmware/../config.json',
                             '/firmware/%2e%2e/config.json','/firmware/mobileye_wifi_0.5.2.bin',
                             '/firmware/mobileye_wifi_9.9.9.bin']:
                    with self.assertRaises(HTTPError) as e:urlopen(base+path)
                    self.assertEqual(e.exception.code,404)
                (root/'outside.bin').write_bytes(image)
                try:
                    (firmware/'mobileye_wifi_0.5.3.bin').symlink_to(root/'outside.bin')
                except OSError: pass
                else:
                    with self.assertRaises(HTTPError) as e:urlopen(base+'/firmware/mobileye_wifi_0.5.3.bin')
                    self.assertEqual(e.exception.code,404)
            finally:
                server.shutdown();server.server_close();thread.join()

if __name__=='__main__':unittest.main()
