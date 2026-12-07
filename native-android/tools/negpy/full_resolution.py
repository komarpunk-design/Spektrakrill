#!/usr/bin/env python3
"""Full-resolution regression using the production host engine (26.04 MP)."""
import argparse,ctypes as C,time,json,resource,hashlib
from pathlib import Path
import numpy as np
from PIL import Image
ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--library',type=Path,required=True);ap.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[2]);ap.add_argument('--output',type=Path,required=True);ap.add_argument('--gpu',action='store_true');ap.add_argument('--mode',default='negpy-pakon');ap.add_argument('--stock',default='kodak_portra_400');ap.add_argument('--recipe',type=Path,help='Optional explicit recipe for active-control full-resolution checks');a=ap.parse_args();r=a.output;r.mkdir(parents=True,exist_ok=True);lib=C.CDLL(str(a.library.resolve()));F=np.ctypeslib.ndpointer(np.float32,flags='C_CONTIGUOUS');I=np.ctypeslib.ndpointer(np.int32,flags='C_CONTIGUOUS')
lib.scanner_render.argtypes=[C.c_char_p,F,C.c_int,C.c_int,C.c_char_p,C.c_char_p,C.c_char_p,C.c_int,C.c_int,C.c_int,F,I];lib.spk_last_error_message.restype=C.c_char_p
w,h=6200,4200
source=np.empty((h,w,3),np.float32)
source[:,:,0]=np.linspace(.01,.8,w);source[:,:,1]=np.linspace(.01,.8,h)[:,None];source[:,:,2]=(source[:,:,0]+source[:,:,1])*.5
out=np.empty_like(source);shape=np.zeros(2,np.int32);before=lib.spk_band_render_bands();start=time.monotonic()
assets=str(a.root/'engine/spektra-core/src/main/assets/spektra').encode()
timings=None
settings=json.loads(a.recipe.read_text()) if a.recipe else {'outputModel':{'mode':a.mode}}
assert settings.get('outputModel',{}).get('mode')==a.mode, 'Recipe mode must match --mode'
recipe=json.dumps(settings).encode();stock=a.stock.encode();gpu_before=lib.spk_gpu_scan_frames()
if a.gpu:
 lib.audit_create.argtypes=[C.c_char_p];lib.audit_create.restype=C.c_void_p;lib.audit_destroy.argtypes=[C.c_void_p]
 lib.audit_render.argtypes=[C.c_void_p,F,C.c_int,C.c_int,C.c_char_p,C.c_char_p,C.c_int,C.c_int,F,I,C.c_void_p]
 engine=lib.audit_create(assets);assert engine;diag=C.create_string_buffer(65536)
 status=lib.audit_render(engine,source,w,h,recipe,stock,0,16|8|32|64,out,shape,diag)
 lib.audit_destroy(engine);timings=json.loads(diag.value)
 assert timings['gpu_scan']['calls']>0 or lib.spk_gpu_scan_frames()>gpu_before,timings
else:
 status=lib.scanner_render(assets,source,w,h,recipe,stock,b'kodak_portra_endura',0,1,0,out,shape)
assert not status,(status,lib.spk_last_error_message());assert tuple(shape)==(w,h);assert np.isfinite(out).all();assert lib.spk_band_render_bands()>before
seconds=time.monotonic()-start
# Write every output pixel and reopen the saved image, preserving dimensions.
p=r/'full-resolution-26mp.png';Image.fromarray(np.uint8(np.clip(out,0,1)*255)).save(p)
with Image.open(p) as im:im.load();assert im.size==(w,h)
report={'pixels':w*h,'dimensions':list(map(int,shape)),'scanner':a.mode,'stock':a.stock,'gpu_scanner_frames':lib.spk_gpu_scan_frames()-gpu_before,'float_storage':'float32','finite':True,'bands':lib.spk_band_render_bands()-before,'host_seconds':seconds,'host_max_rss_kib':resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,'file':p.name,'bytes':p.stat().st_size,'sha256':hashlib.sha256(p.read_bytes()).hexdigest(),'gpu_requested':a.gpu,'timings':timings,'scope':'Host production C++ full-resolution API + PNG round-trip, not Android device performance or Android writer qualification.'}
(r/'full-resolution.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
