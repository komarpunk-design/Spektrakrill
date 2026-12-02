#!/usr/bin/env python3
"""Repeated scanner-only edits on ONE engine/source, recording all production timings."""
import argparse,ctypes as C,json,time
from pathlib import Path
import numpy as np
ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--library',type=Path,required=True);ap.add_argument('--output',type=Path,required=True);ap.add_argument('--size',type=int,default=1024);ap.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[2]);ap.add_argument('--gpu',action='store_true');a=ap.parse_args()
lib=C.CDLL(str(a.library.resolve()));F=np.ctypeslib.ndpointer(np.float32,flags='C_CONTIGUOUS');I=np.ctypeslib.ndpointer(np.int32,flags='C_CONTIGUOUS')
lib.audit_create.argtypes=[C.c_char_p];lib.audit_create.restype=C.c_void_p;lib.audit_destroy.argtypes=[C.c_void_p]
lib.audit_render.argtypes=[C.c_void_p,F,C.c_int,C.c_int,C.c_char_p,C.c_char_p,C.c_int,C.c_int,F,I,C.c_void_p];lib.spk_last_error_message.restype=C.c_char_p
w=a.size;h=w*3//4;x=np.linspace(.002,.8,w,dtype=np.float32);y=np.linspace(.002,.8,h,dtype=np.float32)
scene=np.empty((h,w,3),np.float32);scene[:,:,0]=x;scene[:,:,1]=y[:,None];scene[:,:,2]=(x+y[:,None])*.5
out=np.empty_like(scene);dims=np.zeros(2,np.int32);perf=C.create_string_buffer(65536);engine=lib.audit_create(str(a.root/'engine/spektra-core/src/main/assets/spektra').encode());assert engine
records=[]
for model in ('negpy-frontier','negpy-nikon-ls5000','negpy-pakon'):
 for stage,settings in [('cold',{}),('same',{}),('EV',{'exposure':.25}),('CMY',{'exposure':.25,'cyan':.1}),('contrast',{'contrast':1.1}),('restore',{})]:
  recipe=json.dumps({'outputModel':{'mode':model,**settings}}).encode();start=time.perf_counter()
  status=lib.audit_render(engine,scene,w,h,recipe,b'kodak_portra_400',w,16 if a.gpu else 0,out,dims,perf)
  assert not status,(status,lib.spk_last_error_message());ms=(time.perf_counter()-start)*1000
  raw=perf.value.decode();parsed,tail=json.JSONDecoder().raw_decode(raw)
  assert raw[tail:] in ('','}'),raw
  records.append({'baseline_trailing_brace':raw[tail:]=='}','model':model,'edit':stage,'wall_ms':ms,'timings':parsed,'finite':bool(np.isfinite(out).all()),'min':float(out.min()),'max':float(out.max())})
lib.audit_destroy(engine);a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps({'size':[w,h],'gpu_requested':a.gpu,'records':records},indent=2)+'\n')
print(json.dumps([(r['model'],r['edit'],round(r['wall_ms'],2)) for r in records]))
