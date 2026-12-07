#!/usr/bin/env python3
"""Verify/emit original POSI numbers. No colour look or coefficient fitting."""
from pathlib import Path
import json,hashlib,argparse,struct
root=Path(__file__).resolve().parents[3];doc=root/'docs/upstream/noritsu/vendor_posi_135.json';target=root/'native-android/engine/spektra-core/src/main/cpp/model/noritsu_posi_data.h'
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--check',action='store_true');p.add_argument('--source-root',type=Path);a=p.parse_args();j=json.loads(doc.read_text())
if a.source_root:
 for n,meta in j['source_files'].items():assert hashlib.sha256((a.source_root/n).read_bytes()).hexdigest()==meta['sha256'],n
 b=(a.source_root/'POSI_para.dat').read_bytes();values=struct.unpack_from('<12288H',b,6)
 assert j['film_lut_rgb_u16']==[list(values[i*4096:(i+1)*4096])for i in range(3)]
 assert j['rgb_to_ycc_q10000']==list(struct.unpack_from('<9h',(a.source_root/'POSI_135_COL_calc.dat').read_bytes(),0x1662))
text='/* Original LS-600/EZC6.5 POSI135 calibration numbers; no OEM executable.\n * Origin/hashes/scope: docs/upstream/noritsu/vendor_posi_135.json.\n * Regenerate with tools/noritsu/positive_tables.py. */\n#pragma once\n#include <cstdint>\nnamespace spk::noritsu::posi_data {\n'
text+='inline constexpr uint16_t film_lut[3][4096] = {\n'
for row in j['film_lut_rgb_u16']:
 assert len(row)==4096 and all(0<=x<=65535 for x in row) and all(x<=y for x,y in zip(row,row[1:]))
 text+=' {\n'+',\n'.join('  '+','.join(map(str,row[i:i+24]))for i in range(0,4096,24))+'\n },\n'
text+='};\ninline constexpr int16_t matrix[9] = {'+','.join(map(str,j['rgb_to_ycc_q10000']))+'};\n}\n'
if a.check:assert target.read_text()==text,'POSI data differs from source; regenerate'
else:target.write_text(text)
print('PASS original POSI table/header and source checks')
