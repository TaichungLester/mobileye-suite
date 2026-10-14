"""Offline RSA signing for ADAS remote OTA. Never distribute the private key."""
import argparse
import base64
import hashlib
import json
import re
import time
from pathlib import Path
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding, rsa

ALLOWED_PREFIXES = ('https://www.matificial.com/', 'https://matificial.com/',
                    'https://lestercubi.tailbd3f34.ts.net/')

def canonical(m):
    return ('ADAS-OTA-V1\n' + '\n'.join(str(m[k]) for k in
            ('command_id', 'sequence', 'target_mac', 'version', 'url', 'size', 'sha256', 'expires_time_ms'))
            + '\n1\n').encode('ascii')

def validate(m):
    if not re.fullmatch(r'[A-Za-z0-9_-]{1,64}', m['command_id']):
        raise ValueError('command_id must be 1..64 ASCII letters/digits/_/-')
    if type(m['sequence']) is not int or not 1 <= m['sequence'] <= 4294967295:
        raise ValueError('sequence must increase for each device command (1..4294967295)')
    if not re.fullmatch(r'(?:[0-9A-F]{2}:){5}[0-9A-F]{2}', m['target_mac']):
        raise ValueError('target_mac must be uppercase MAC; wildcard updates are forbidden')
    if not re.fullmatch(r'\d{1,4}\.\d{1,4}\.\d{1,4}', m['version']):
        raise ValueError('invalid version')
    if not (m['url'].startswith(ALLOWED_PREFIXES) and len(m['url']) < 384 and
            all(33 <= ord(c) <= 126 for c in m['url']) and '#' not in m['url']):
        raise ValueError('URL must be an allowlisted HTTPS URL without spaces/fragments')
    if not 288 <= m['size'] <= 3145728 or not re.fullmatch('[0-9a-f]{64}', m['sha256']):
        raise ValueError('invalid image size/SHA256')
    if m.get('maintenance') is not True:
        raise ValueError('operator must authorize a parked maintenance update')

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--generate-key', action='store_true')
    p.add_argument('--private-key', required=True)
    p.add_argument('--public-key')
    p.add_argument('--firmware')
    p.add_argument('--command-id')
    p.add_argument('--sequence', type=int)
    p.add_argument('--target-mac')
    p.add_argument('--url')
    p.add_argument('--expires-minutes', type=int, default=60)
    p.add_argument('--maintenance', action='store_true', help='operator confirms parked maintenance window')
    p.add_argument('--output')
    a = p.parse_args()
    private = Path(a.private_key)
    if a.generate_key:
        if not a.public_key: p.error('--public-key required')
        public = Path(a.public_key)
        if private.exists() or public.exists(): p.error('refusing to overwrite existing keys')
        key = rsa.generate_private_key(public_exponent=65537, key_size=3072)
        private.parent.mkdir(parents=True, exist_ok=True)
        public.parent.mkdir(parents=True, exist_ok=True)
        with private.open('xb') as f:
            f.write(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                      serialization.NoEncryption()))
        with public.open('xb') as f:
            f.write(key.public_key().public_bytes(serialization.Encoding.PEM,
                                                  serialization.PublicFormat.SubjectPublicKeyInfo))
        print('Generated RSA-3072 key pair. Keep the private key offline; only embed/share the public key.')
        return
    if not all((a.firmware, a.command_id, a.sequence, a.target_mac, a.url, a.output, a.maintenance)):
        p.error('firmware/command-id/target-mac/url/output and explicit --maintenance required')
    if not 1 <= a.expires_minutes <= 1440: p.error('expiry must be 1..1440 minutes')
    image = Path(a.firmware).read_bytes()
    if len(image)<288 or image[0]!=0xe9 or image[12:14]!=b'\x09\x00' or image[23]!=1:
        p.error('expected hashed ESP32-S3 application image')
    version = image[48:80].split(b'\0',1)[0].decode('ascii')
    project = image[80:112].split(b'\0',1)[0].decode('ascii')
    if project!='mobileye_wifi' or tuple(map(int,version.split('.'))) < (0,4,0):
        p.error('remote OTA requires mobileye_wifi 0.4.0 or later')
    m = dict(command_id=a.command_id, sequence=a.sequence, target_mac=a.target_mac.upper(), version=version, url=a.url,
             size=len(image), sha256=hashlib.sha256(image).hexdigest(),
             expires_time_ms=int(time.time()*1000)+a.expires_minutes*60000, maintenance=True)
    validate(m)
    key = serialization.load_pem_private_key(private.read_bytes(), password=None)
    if not isinstance(key, rsa.RSAPrivateKey) or key.key_size!=3072:
        p.error('expected RSA-3072 private key')
    m['signature'] = base64.b64encode(key.sign(canonical(m), padding.PKCS1v15(), hashes.SHA256())).decode()
    Path(a.output).write_text(json.dumps({'ota':m}, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print('Signed command written. Upload the exact .bin separately; do not send the private key.')

if __name__ == '__main__': main()
