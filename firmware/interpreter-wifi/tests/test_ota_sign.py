import base64
import copy
import importlib.util
import unittest
import subprocess
import sys
import tempfile
from pathlib import Path
from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import rsa, padding
spec=importlib.util.spec_from_file_location('ota_sign',Path(__file__).parents[1]/'tools'/'ota_sign.py')
sign=importlib.util.module_from_spec(spec);spec.loader.exec_module(sign)

class SigningTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls): cls.key=rsa.generate_private_key(public_exponent=65537,key_size=3072)
    def manifest(self):
        return dict(command_id='test_1',sequence=1,target_mac='28:84:85:56:8A:EC',version='0.4.1',
                    url='https://lestercubi.tailbd3f34.ts.net/firmware/test.bin',size=10000,
                    sha256='0123456789abcdef'*4,expires_time_ms=2000000,maintenance=True)
    def test_canonical_contract(self):
        m=self.manifest();sign.validate(m)
        expected=('ADAS-OTA-V1\ntest_1\n1\n28:84:85:56:8A:EC\n0.4.1\n'
                  'https://lestercubi.tailbd3f34.ts.net/firmware/test.bin\n10000\n'
                  + '0123456789abcdef'*4 + '\n2000000\n1\n').encode()
        self.assertEqual(sign.canonical(m),expected)
    def test_signature_and_tampering(self):
        m=self.manifest();signature=self.key.sign(sign.canonical(m),padding.PKCS1v15(),hashes.SHA256())
        self.assertEqual(len(base64.b64encode(signature)),512)
        self.key.public_key().verify(signature,sign.canonical(m),padding.PKCS1v15(),hashes.SHA256())
        for field,value in [('sequence',2),('target_mac','AA:BB:CC:DD:EE:FF'),('version','0.4.2'),('url','https://www.matificial.com/a'),('sha256','0'*64),('size',11000),('expires_time_ms',2100000)]:
            changed=copy.copy(m);changed[field]=value
            with self.assertRaises(InvalidSignature):self.key.public_key().verify(signature,sign.canonical(changed),padding.PKCS1v15(),hashes.SHA256())
    def test_manifest_validation(self):
        for field,value in [('sequence',0),('sequence',1.5),('target_mac','*'),('maintenance',False),('url','https://www.matificial.com.evil/a'),('command_id','x\ny')]:
            m=self.manifest();m[field]=value
            with self.assertRaises(ValueError):sign.validate(m)
    def test_cli_and_c_canonical(self):
        with tempfile.TemporaryDirectory(prefix='adas_ota_sign_test_') as tmp:
            tmp=Path(tmp);private=tmp/'private.pem';public=tmp/'public.pem';image=tmp/'app.bin';output=tmp/'command.json'
            script=Path(__file__).parents[1]/'tools'/'ota_sign.py'
            subprocess.run([sys.executable,str(script),'--generate-key','--private-key',str(private),'--public-key',str(public)],check=True,capture_output=True)
            firmware=bytearray(300);firmware[0]=0xe9;firmware[1]=3;firmware[12]=9;firmware[23]=1
            firmware[28:32]=(256).to_bytes(4,'little');firmware[32:36]=(0xabcd5432).to_bytes(4,'little')
            firmware[48:53]=b'0.4.0';firmware[80:93]=b'mobileye_wifi';image.write_bytes(firmware)
            subprocess.run([sys.executable,str(script),'--private-key',str(private),'--firmware',str(image),
                            '--command-id','test_1','--sequence','1','--target-mac','AA:BB:CC:DD:EE:FF',
                            '--url','https://www.matificial.com/firmware/test.bin','--maintenance','--output',str(output)],check=True,capture_output=True)
            import json
            m=json.loads(output.read_text())['ota'];key=serialization.load_pem_public_key(public.read_bytes())
            signature=base64.b64decode(m['signature']);key.verify(signature,sign.canonical(m),padding.PKCS1v15(),hashes.SHA256())
            executable=Path(__file__).parent/'test_remote_ota_policy.exe'
            result=subprocess.run([str(executable),str(output)],check=True,capture_output=True,text=True)
            c_text=result.stdout.split('CANONICAL_BEGIN\n',1)[1].split('CANONICAL_END\n',1)[0].encode('ascii')
            self.assertEqual(c_text,sign.canonical(m));key.verify(signature,c_text,padding.PKCS1v15(),hashes.SHA256())
if __name__=='__main__':unittest.main()
