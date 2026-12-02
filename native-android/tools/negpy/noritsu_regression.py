#!/usr/bin/env python3
"""Dump deterministic Noritsu cases from one library, or compare with a prior dump.
Run baseline and changed libraries in separate processes to avoid C++ TLS/ODR mixing.
"""
import argparse,ctypes as C,json,hashlib
from pathlib import Path
import numpy as np
ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--library',type=Path,required=True);ap.add_argument('--output',type=Path,required=True);ap.add_argument('--compare',type=Path);ap.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[2]);a=ap.parse_args();a.output.mkdir(parents=True,exist_ok=True)
lib=C.CDLL(str(a.library.resolve()));F=np.ctypeslib.ndpointer(np.float32,flags='C_CONTIGUOUS');I=np.ctypeslib.ndpointer(np.int32,flags='C_CONTIGUOUS')
lib.scanner_render.argtypes=[C.c_char_p,F,C.c_int,C.c_int,C.c_char_p,C.c_char_p,C.c_char_p,C.c_int,C.c_int,C.c_int,F,I];lib.spk_last_error_message.restype=C.c_char_p
h,w=192,256;x=np.linspace(.001,.8,w,dtype=np.float32);y=np.linspace(.001,.8,h,dtype=np.float32);gradient=np.empty((h,w,3),np.float32);gradient[:,:,0]=x;gradient[:,:,1]=y[:,None];gradient[:,:,2]=(x+y[:,None])*.5
recipes={'original':{'outputModel':{'mode':'noritsu-ls600'}},'operators':{'outputModel':{'mode':'noritsu-ls600','noritsuGamma':1.17,'noritsuSaturation':.9,'noritsuUo':2,'noritsuLow':110}},'factory':{'noritsuJobId':'ls600-g0t1-neutral-v1','outputModel':{'mode':'noritsu-ls600','noritsuJobEnabled':True,'noritsuJobNormalize':True,'noritsuLocalContrast':True,'noritsuFilmSharp':True,'noritsuHueSat':True}}}
records=[]
for stock in ['kodak_portra_400','kodak_ektar_100']:
 for scene_name,scene in [('gradient',gradient),('patches',np.ascontiguousarray(np.round(gradient*6)/6))]:
  for name,recipe in recipes.items():
   output=np.empty_like(scene);dims=np.zeros(2,np.int32)
   status=lib.scanner_render(str(a.root/'engine/spektra-core/src/main/assets/spektra').encode(),scene,w,h,json.dumps(recipe).encode(),stock.encode(),b'kodak_portra_endura',0,1,0,output,dims)
   assert not status,(status,lib.spk_last_error_message())
   stem=f'{stock}-{scene_name}-{name}';np.save(a.output/(stem+'.npy'),output)
   item={'name':stem,'sha256':hashlib.sha256(output.tobytes()).hexdigest()}
   if a.compare:
    old=np.load(a.compare/(stem+'.npy'));item['max_abs_error']=float(np.abs(old-output).max());item['byte_identical']=old.tobytes()==output.tobytes();assert item['byte_identical'],item
   records.append(item)
(a.output/'noritsu-regression.json').write_text(json.dumps({'cases':len(records),'results':records},indent=2)+'\n');print(json.dumps({'cases':len(records),'byte_identical':all(r.get('byte_identical',True) for r in records)}))
