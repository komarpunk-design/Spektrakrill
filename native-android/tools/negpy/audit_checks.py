#!/usr/bin/env python3
"""Physical-density, CPU/GPU and cache regression checks against original NegPy.
Requires a Vulkan-enabled host build; actually dispatched work is mandatory.
"""
import argparse,ctypes as C,itertools,json
from pathlib import Path
import numpy as np
from negpy.features.exposure.logic import per_channel_curve_params,apply_characteristic_curve
from negpy.features.exposure.papers import PAPER_PROFILES
from negpy.features.exposure.print_lut import load_print_lut,tetra_lookup

ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--library',type=Path,required=True);ap.add_argument('--physical-reference',type=Path,required=True);ap.add_argument('--output',type=Path,required=True);ap.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[2]);a=ap.parse_args();a.output.mkdir(parents=True,exist_ok=True)
lib=C.CDLL(str(a.library.resolve()));F=np.ctypeslib.ndpointer(np.float32,flags='C_CONTIGUOUS')
lib.negpy_gpu_transform.argtypes=[C.c_char_p,F,C.c_int,C.c_int,C.c_double,C.c_double,C.c_int,F,C.c_void_p]
lib.negpy_spectral.argtypes=[C.c_char_p,C.c_char_p,F,C.c_int,F,F]
lib.negpy_stage.argtypes=[C.c_char_p,C.c_char_p,F,C.c_int,C.c_int,C.c_int,C.c_int,C.c_int,C.c_void_p,F,C.c_void_p]
lib.negpy_cache_create.restype=C.c_void_p;lib.negpy_cache_destroy.argtypes=[C.c_void_p]
assets=a.root/'engine/spektra-core/src/main/assets/spektra';rng=np.random.default_rng(20261202)
models={'frontier':'negpy-frontier','nikon_scan':'negpy-nikon-ls5000','pakon':'negpy-pakon'};results=[]
def check(name,error,tol,**meta):
 error=float(error);record={'name':name,'error':error,'tolerance':tol,**meta};results.append(record)
 (a.output/'audit-checks.json').write_text(json.dumps({'status':'RUNNING','checks':results},indent=2)+'\n')
 assert np.isfinite(error) and error<=tol,record

def reference(key,u,anchor=.46,contrast=1):
 profile=PAPER_PROFILES[key];s,v,_=per_channel_curve_params(float(np.clip(115/contrast,50,180)),1,False,0,None,None,paper=profile,anchor=anchor)
 return apply_characteristic_curve(u,*((v[c],s[c]) for c in range(3)),paper=profile,d_min=0,bpc=True)

def gpu_transform(mode,u,operation=1,anchor=.46,contrast=1,encoded=0):
 source=np.ascontiguousarray(u,np.float32);out=np.empty_like(source);diag=C.create_string_buffer(1024)
 status=lib.negpy_gpu_transform(mode.encode(),source,source.size//3,operation,anchor,contrast,encoded,out,diag);d=json.loads(diag.value)
 assert not status and d['engaged'] and d['dispatches']>0,d
 return out,d

def stage(stock,mode,density,gpu=0,cs=1,encoded=0,cache=None,**settings):
 source=np.ascontiguousarray(density,np.float32);out=np.empty_like(source);diag=C.create_string_buffer(16384)
 recipe=json.dumps({'outputModel':{'mode':mode,'autoSetup':False,**settings}})
 status=lib.negpy_stage(str(assets/'profiles'/f'{stock}.json').encode(),recipe.encode(),source,source.shape[1],source.shape[0],cs,encoded,gpu,cache,out,diag)
 assert status==0,(stock,mode,diag.value)
 return out,json.loads(diag.value)

def operators(d):return {x['stage']:x for x in d['operators']}

# 1. Dimensional contract, independent spectral reference, NOT self-consistency at
# an already normalized boundary. This test fails on the 9.79 derivative adapter.
for p in a.physical_reference.glob('*.npz'):
 data=np.load(p);density=np.ascontiguousarray(data['density'],np.float32);u=np.empty_like(density);out=np.empty_like(density)
 status=lib.negpy_spectral(str(assets/'profiles'/f'{p.stem}.json').encode(),b'negpy-frontier',density,len(density),u,out);assert not status
 check(p.stem+'/physical-optical-density-units',np.max(np.abs(u[:,1]-data['expected_green'])),3e-6)
 assert data['green_log'][-3]>0,'headroom sample must be above sensor white'
 assert abs(u[-3,1]-u[-2,1])>.01,'above-white source values were clipped together'
 check(p.stem+'/preserved-above-white-headroom',0,0)

# 2. Every original lattice node and six tetrahedra, independently of the tone.
for key,mode in models.items():
 lut=load_print_lut(key)
 points=np.stack(np.meshgrid(*[np.linspace(0,float(v),33) for v in lut.e_max],indexing='ij'),-1).reshape(-1,3)
 points=np.ascontiguousarray(np.vstack([points,rng.uniform(-.5,3.5,(3000,3)),list(itertools.permutations([.12,.34,.56]))]),np.float32)
 expected=np.array([tetra_lookup(lut.table,lut.e_max,*map(float,v)) for v in points])
 out,diag=gpu_transform(mode,points,operation=3)
 check(key+'/GPU-original-LUT-all-nodes',np.max(np.abs(out-expected)),2e-6,samples=len(points))
 for name,u in [('neutral',np.repeat(np.linspace(-1,2,4097,dtype=np.float32)[None,:,None],3,2)),('random',rng.uniform(-1,2,(97,103,3)).astype(np.float32))]:
  for anchor,contrast in ((.46,1),(.34,.5),(.58,2),(.4137,1.37)):
   expected=reference(key,u,anchor,contrast)
   for encoded in (0,1):
    out,diag=gpu_transform(mode,u,anchor=anchor,contrast=contrast,encoded=encoded)
    target=expected if not encoded else np.clip(expected,0,1)**(1/2.19921875)
    check(f'{key}/{name}/GPU-vs-NegPy/{anchor}/{contrast}/encoded-{encoded}',np.max(np.abs(out-target)),3e-4 if encoded else 3e-6,samples=u.size//3)
    # Warm changes must not re-upload any LUT or receiver table.
    check(key+'/persistent-GPU-LUTs',diag['static_upload_bytes'],0)

# 3. Complete spectral adapter + tone + 3D LUT + each output matrix/OETF,
# actual production dispatcher and safety gate, all three models / 4 stocks.
density=rng.uniform(-.15,3,(96,128,3)).astype(np.float32)
for stock in ['kodak_portra_400','kodak_ektar_100','negs_harman_phoenix_200','negs_ilford_hp5_plus_6p5min']:
 for mode in models.values():
  for cs in range(6):
   for encoded in (0,1):
    cpu,_=stage(stock,mode,density,cs=cs,encoded=encoded)
    actual,d=stage(stock,mode,density,gpu=1,cs=cs,encoded=encoded)
    ops=operators(d);assert ops['negpy_tone_lut_matrix']['gpu_passes']>0,(stock,mode,cs,encoded,d)
    check(f'{stock}/{mode}/complete-CPU-GPU/space-{cs}/encoded-{encoded}',np.max(np.abs(actual-cpu)),3e-4 if encoded else 2e-4)

# 4. Persistent per-engine/input cache: corrections cannot change/recompute film
# densities; scanner switches reuse the same normalized plane and original LUTs.
stock='kodak_portra_400';mode='negpy-frontier';cache=lib.negpy_cache_create();assert cache
try:
 first,d=stage(stock,mode,density,gpu=1,cache=cache)
 for correction in ({'exposure':.7},{'cyan':.3,'magenta':-.1},{'contrast':1.37},{'blackPoint':.02,'whitePoint':1.1}):
  actual,d=stage(stock,mode,density,gpu=1,cache=cache,**correction);cpu,_=stage(stock,mode,density,**correction)
  ops=operators(d);assert ops['negpy_tone_lut_matrix']['gpu_passes']>0,d
  assert ops['negpy_spectral_normalize']['cache_hits']>0,d
  assert ops['negpy_tone_lut_matrix']['table_hits']>0,d
  check('warm-correction/CPU-GPU/'+json.dumps(correction),np.max(np.abs(actual-cpu)),2e-4)
 changed=density.copy();changed[::4,::4]+=.2
 actual,d=stage(stock,mode,changed,gpu=1,cache=cache)
 cpu,_=stage(stock,mode,changed)
 check('changed-source/invalidates-normalized-cache',np.max(np.abs(actual-cpu)),2e-4)
 assert np.max(np.abs(actual-first))>.01
 for mode in models.values():
  actual,d=stage(stock,mode,density,gpu=1,cache=cache);cpu,_=stage(stock,mode,density)
  check(mode+'/switch-receiver-retains-input-contract',np.max(np.abs(actual-cpu)),2e-4)
finally:lib.negpy_cache_destroy(cache)

(a.output/'audit-checks.json').write_text(json.dumps({'status':'PASS','cases':len(results),'checks':results,'scope':'Actual Vulkan dispatch on selected ICD; not an Android device performance claim.'},indent=2)+'\n')
print(json.dumps({'status':'PASS','cases':len(results),'max_linear_CPU_GPU':max(x['error'] for x in results if '/complete-CPU-GPU/' in x['name'] and x['name'].endswith('encoded-0')),'max_encoded_CPU_GPU':max(x['error'] for x in results if '/complete-CPU-GPU/' in x['name'] and x['name'].endswith('encoded-1'))}))
