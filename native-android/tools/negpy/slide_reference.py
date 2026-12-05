#!/usr/bin/env python3
"""Independent slide transmission/colour oracle plus photo and IT8 output fixtures.
Run in the existing colour-science oracle, not the NegPy environment.
"""
import argparse,ctypes as C,json
from pathlib import Path
import numpy as np
import colour
from PIL import Image
ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--library',type=Path,required=True);ap.add_argument('--output',type=Path,required=True);ap.add_argument('--fixtures',type=Path,required=True);ap.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[2]);a=ap.parse_args();a.output.mkdir(parents=True,exist_ok=True)
lib=C.CDLL(str(a.library));F=np.ctypeslib.ndpointer(np.float32,flags='C_CONTIGUOUS');I=np.ctypeslib.ndpointer(np.int32,flags='C_CONTIGUOUS')
lib.scanner_render.argtypes=[C.c_char_p,F,C.c_int,C.c_int,C.c_char_p,C.c_char_p,C.c_char_p,C.c_int,C.c_int,C.c_int,F,I]
lib.scanner_film_density.argtypes=[C.c_char_p,F,C.c_int,C.c_int,C.c_char_p,F]
assets=a.root/'engine/spektra-core/src/main/assets/spektra'
shape=colour.SpectralShape(380,780,5);spd=colour.SDS_ILLUMINANTS['D50'].copy().align(shape).values;cmf=colour.MSDS_CMFS['CIE 1931 2 Degree Standard Observer'].copy().align(shape).values;norm=np.sum(spd*cmf[:,1]);white=colour.XYZ_to_xy(spd@cmf/norm)
checks=[]
def render(scene,stock,mode='digital',cs=2,encoded=0,**settings):
 h,w=scene.shape[:2];out=np.empty_like(scene);dims=np.zeros(2,np.int32)
 status=lib.scanner_render(str(assets).encode(),scene,w,h,json.dumps({'outputModel':{'mode':mode,**settings}}).encode(),stock.encode(),b'kodak_portra_endura',0,encoded,cs,out,dims)
 assert status==0,(stock,mode,status)
 assert tuple(dims)==(w,h) and np.isfinite(out).all()
 return out
for name,path in [('portrait','readme/banner.jpg'),('IT8','targets/it87_test_chart_2.jpg')]:
 im=Image.open(a.fixtures/path).convert('RGB');im.thumbnail((240,180));rgb=colour.cctf_decoding(np.asarray(im,dtype=np.float64)/255,function='sRGB');scene=np.ascontiguousarray(colour.RGB_to_RGB(rgb,'sRGB','ProPhoto RGB',chromatic_adaptation_transform='CAT02'),np.float32)
 h,w=scene.shape[:2]
 for stock in ['kodak_ektachrome_100','fujifilm_provia_100f','fujifilm_velvia_100','negs_fujifilm_velvia_50']:
  density=np.empty_like(scene);status=lib.scanner_film_density(str(assets).encode(),scene,w,h,stock.encode(),density);assert not status
  d=json.loads((assets/'profiles'/f'{stock}.json').read_text())['data'];base=np.array(d['base_density'],np.float32).astype(np.float64);dye=np.array(d['channel_density'],np.float32).astype(np.float64)
  trans=np.nan_to_num(10.**(-(density.astype(np.float64)@dye.T+base)),nan=0.)
  xyz=(trans*spd)@cmf/norm
  expected=colour.XYZ_to_RGB(np.maximum(xyz,0)+1e-10,'ProPhoto RGB',illuminant=white,chromatic_adaptation_transform='CAT02',apply_cctf_encoding=False)
  for ev in [0.,-.7]:
   actual=render(scene,stock,exposure=ev)
   err=float(np.max(np.abs(actual-np.clip(expected*2.**ev,0,1))))
   checks.append({'stock':stock,'fixture':name,'EV':ev,'physical_reference_error':err,'tolerance':3e-6});assert err<3e-6,checks[-1]
  for mode in ['digital','auto-levels','lab-scan']:
   rendered=render(scene,stock,mode,cs=0,encoded=1)
   Image.fromarray(np.uint8(np.clip(rendered,0,1)*255)).save(a.output/f'{stock}-{name}-{mode}.png')
(a.output/'physical-slide-checks.json').write_text(json.dumps({'status':'PASS','oracle':'colour-science '+colour.__version__,'cases':len(checks),'checks':checks,'scope':'Spectral transmission from production density taps; independent D50 integration/CAT02, no negative normalization or inversion.'},indent=2)+'\n');print(json.dumps({'status':'PASS','cases':len(checks),'max_error':max(c['physical_reference_error'] for c in checks)}))
