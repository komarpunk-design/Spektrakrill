#!/usr/bin/env python3
"""Import pinned NegPy scanner data without rebaking, filtering or fitting nodes."""
from pathlib import Path
import sys,json,hashlib,shutil,argparse
import numpy as np
REV='95003af8f82a1f9e2fc284b3456f0b4cbff2e667'
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('upstream',type=Path);p.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[2]);a=p.parse_args();sys.path.insert(0,str(a.upstream))
 pinned=json.loads((Path(__file__).parent/'upstream-files.json').read_text())
 for path,sha in pinned.items():
  assert hashlib.sha256((a.upstream/path).read_bytes()).hexdigest()==sha, 'Not the pinned NegPy source: '+path
 from negpy.features.exposure.papers import PAPER_PROFILES,effective_constants
 from negpy.features.exposure.logic import _reference_linear_value,default_grade_range,grade_to_slope
 from negpy.features.exposure.print_lut import load_print_lut,lut_black_luminance
 dest=a.root/'engine/spektra-core/src/main/assets/spektra/negpy';dest.mkdir(parents=True,exist_ok=True)
 cpp=a.root/'engine/spektra-core/src/main/cpp/model/negpy_tables.inc'
 lines=['// Generated from NegPy '+REV+'; GPL-3.0-only. Do not hand edit.'];meta={'upstream':'https://github.com/marcinz606/NegPy','commit':REV,'license':'GPL-3.0-only','profiles':{},'upstream_file_sha256':pinned}
 for key in ['frontier','nikon_scan','pakon']:
  lut=load_print_lut(key);profile=PAPER_PROFILES[key];c=effective_constants(profile);source=a.upstream/'negpy/features/exposure/print_luts'/f'{key}.npz';shutil.copy2(source,dest/source.name)
  assert lut.table.shape==(33,33,33,3) and np.isfinite(lut.table).all()
  assert np.all(lut.e_max==lut.e_max[0]) and lut.e_max[0]>0
  lines.append('static const float table_'+key+'[] = {')
  flat=lut.table.ravel()
  for i in range(0,len(flat),6):lines.append(','.join(float(v).hex()+'f' for v in flat[i:i+6])+',')
  lines.append('};')
  values=[float(lut.e_max[0]),profile.d_max,c['shoulder_sharpness_base'],c['toe_sharpness_base'],c['paper_midtone_gamma'],c['paper_gamma_width'],_reference_linear_value(0,profile),grade_to_slope(115,None,profile.slope_gain),lut_black_luminance(lut,(0,0,0),(profile.d_max,)*3),default_grade_range()]
  lines.append('static const Model model_'+key+' = {table_'+key+','+','.join(format(v,'.17g') for v in values)+'};')
  raw=lut.table.astype('<f4').tobytes();meta['profiles'][key]={'file':source.name,'sha256':hashlib.sha256(source.read_bytes()).hexdigest(),'node_sha256':hashlib.sha256(raw).hexdigest(),'source':lut.source,'shape':list(lut.table.shape),'e_max':lut.e_max.tolist(),'parameters':values}
 shutil.copy2(a.upstream/'LICENSE',dest/'LICENSE-NegPy.txt')
 shutil.copy2(a.upstream/'NOTICE.md',dest/'NOTICE-NegPy.md')
 shutil.copy2(a.upstream/'tests/fixtures/RGBScan.icc',dest/'RGBScan.icc')
 meta['pakon_icc']={'file':'RGBScan.icc','copyright':'No copyright, public domain','sha256':hashlib.sha256((dest/'RGBScan.icc').read_bytes()).hexdigest()}
 (dest/'PROVENANCE.json').write_text(json.dumps(meta,indent=2)+'\n');cpp.write_text('\n'.join(lines)+'\n');print(json.dumps(meta,indent=2))
if __name__=='__main__':main()
