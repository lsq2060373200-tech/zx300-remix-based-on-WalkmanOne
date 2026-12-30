#!/usr/bin/env python3
"""Fetch pinned cJSON and extract the authored QR/hotkey additions for tests."""
import hashlib
import json
from pathlib import Path
import urllib.request
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'build/audio-test-deps'
def main():
 OUT.mkdir(parents=True,exist_ok=True)
 pin=json.loads((ROOT/'tools/pan/dependencies.json').read_text())['cJSON']
 for name,sha in pin['files'].items():
  path=OUT/name
  if not path.exists():
   with urllib.request.urlopen(pin['base_url']+name,timeout=60) as r:data=r.read()
   if hashlib.sha256(data).hexdigest()!=sha:raise ValueError('cJSON checksum mismatch')
   path.write_bytes(data)
  if hashlib.sha256(path.read_bytes()).hexdigest()!=sha:raise ValueError('Cached cJSON checksum mismatch')
 for name in ('qrcodegen.c','qrcodegen.h'):
  (OUT/name).write_bytes((ROOT/'third_party/qrcodegen'/name).read_bytes())
if __name__=='__main__':main()
