#!/usr/bin/env python3
"""Compare production C++ against an unmodified, separately built NegPy oracle.

PYTHONPATH=<NegPy checkout> python verify.py --library build/libscanner_oracle.so
  --root ../../ --fixtures <spektrafilm Python checkout>/img --output results
Requires numpy, Pillow, imagecodecs and the upstream negpy_core wheel.
"""
import argparse,ctypes as C,hashlib,itertools,json
from pathlib import Path
import numpy as np
import negpy_core
from PIL import Image
from negpy.features.exposure.logic import apply_characteristic_curve,per_channel_curve_params
from negpy.features.exposure.papers import PAPER_PROFILES
from negpy.features.exposure.print_lut import load_print_lut,tetra_lookup

F=np.ctypeslib.ndpointer(dtype=np.float32,flags='C_CONTIGUOUS')
D=np.ctypeslib.ndpointer(dtype=np.float64,flags='C_CONTIGUOUS')
I=np.ctypeslib.ndpointer(dtype=np.int32,flags='C_CONTIGUOUS')
MODES={'frontier':'negpy-frontier','nikon_scan':'negpy-nikon-ls5000','pakon':'negpy-pakon'}

def reference(key,u,anchor=.46,contrast=1):
 p=PAPER_PROFILES[key]
 slopes,pivots,_=per_channel_curve_params(float(np.clip(115/contrast,50,180)),1,False,0,None,None,paper=p,anchor=anchor)
 return apply_characteristic_curve(u,*((pivots[c],slopes[c]) for c in range(3)),paper=p,d_min=0,bpc=True)

def main():
 ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--library',type=Path,required=True);ap.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[2]);ap.add_argument('--fixtures',type=Path,required=True);ap.add_argument('--output',type=Path,required=True);a=ap.parse_args()
 a.output.mkdir(parents=True,exist_ok=True);lib=C.CDLL(str(a.library.resolve()))
 lib.negpy_curve.argtypes=[C.c_char_p,F,F,C.c_int,C.c_double,C.c_double]
 lib.negpy_tetra.argtypes=[C.c_char_p,D,D,C.c_int]
 lib.negpy_meter.argtypes=[F,C.c_int,C.c_int];lib.negpy_meter.restype=C.c_double
 lib.negpy_spectral.argtypes=[C.c_char_p,C.c_char_p,F,C.c_int,F,F]
 lib.scanner_render.argtypes=[C.c_char_p,F,C.c_int,C.c_int,C.c_char_p,C.c_char_p,C.c_char_p,C.c_int,C.c_int,C.c_int,F,I]
 lib.scanner_film_density.argtypes=[C.c_char_p,F,C.c_int,C.c_int,C.c_char_p,F]
 lib.spk_set_band_render_limits.argtypes=[C.c_int64,C.c_int64]
 lib.spk_last_error_message.restype=C.c_char_p
 rng=np.random.default_rng(20261202);results=[]
 def check(name,error,tol,**info):
  error=float(error);results.append(dict(name=name,error=error,tolerance=tol,**info));assert np.isfinite(error) and error<=tol,(name,error,tol)
 def curve(key,u,anchor=.46,contrast=1):
  u=np.ascontiguousarray(u,np.float32);out=np.empty_like(u);lib.negpy_curve(MODES[key].encode(),u,out,u.size//3,anchor,contrast);return out
 def render(u,mode,stock='kodak_portra_400',paper='kodak_portra_endura',preview=0,encode=0,cs=1,**settings):
  out=np.zeros_like(u);shape=np.zeros(2,np.int32);recipe=json.dumps({'outputModel':{'mode':mode,**settings}})
  status=lib.scanner_render(str(a.root/'engine/spektra-core/src/main/assets/spektra').encode(),np.ascontiguousarray(u,np.float32),u.shape[1],u.shape[0],recipe.encode(),stock.encode(),paper.encode(),preview,encode,cs,out,shape)
  assert not status,(status,lib.spk_last_error_message().decode(),mode,stock)
  return out.reshape(-1,3)[:int(shape.prod())].reshape(shape[1],shape[0],3)
 # Numeric targets: neutral staircase, saturated patch combinations, smooth gradients,
 # extrapolated negative exposure values, and real photograph/IT8 image samples.
 neutral=np.repeat(np.linspace(-.75,1.75,4097,dtype=np.float32)[:,None],3,1)[None]
 patches=np.array(list(itertools.product([-.2,0,.18,.46,.75,1,1.2],repeat=3)),np.float32)[None]
 x=np.linspace(0,1,257,dtype=np.float32);xx,yy=np.meshgrid(x,x)
 gradient=np.stack([xx,yy,(xx+yy)/2],-1)
 photo=Image.open(a.fixtures/'readme/banner.jpg').convert('RGB');photo.thumbnail((320,240));photo=np.asarray(photo,np.float32)/255
 chart=Image.open(a.fixtures/'targets/it87_test_chart_2.jpg').convert('RGB');chart.thumbnail((320,240));chart=np.asarray(chart,np.float32)/255
 # Equivalent normalized inputs, not a claim that display JPEG equals physical negative.
 inputs={'neutral':neutral,'patches':patches,'gradient':gradient,'photo':1-photo,'IT8':1-chart,'random':rng.uniform(-1,2,(101,97,3)).astype(np.float32)}
 for key,mode in MODES.items():
  lut=load_print_lut(key)
  coords=np.stack(np.meshgrid(*[np.linspace(0,float(v),33) for v in lut.e_max],indexing='ij'),-1).reshape(-1,3)
  # Include every lattice node, all six tetrahedra and out-of-domain coordinates.
  coords=np.ascontiguousarray(np.vstack([coords,rng.uniform(-.5,3.5,(3000,3)),np.array(list(itertools.permutations([.12,.34,.56])))]),np.float64)
  got=np.empty_like(coords);lib.negpy_tetra(mode.encode(),coords,got,len(coords))
  expected=np.array([tetra_lookup(lut.table,lut.e_max,*v) for v in coords])
  check(key+'/tetra-all-nodes-and-faces',np.max(np.abs(got-expected)),2e-14,samples=len(coords))
  for name,u in inputs.items():
   for anchor,contrast in ((.46,1),(.34,.5),(.58,2),(.4137,1.37)):
    got=curve(key,u,anchor,contrast);expected=reference(key,u,anchor,contrast)
    check(f'{key}/{name}/{anchor}/{contrast}',np.max(np.abs(got-expected)),1.2e-7,samples=u.size//3)
   if name in ('photo','IT8','gradient'):
    Image.fromarray(np.uint8(np.clip(curve(key,u),0,1)**(1/2.19921875)*255)).save(a.output/f'{key}-{name}.png')
  got=curve(key,neutral)
  check(key+'/neutral-monotonic',max(0,np.diff(got[0,:,1]).max()),2e-7)
  source_spread=float(np.ptp(reference(key,neutral),axis=-1).max())
  check(key+'/neutral-channel-spread',np.ptp(got,axis=-1).max(),source_spread+2e-7,original_spread=source_spread)
 # Original meter, including small/flat/non-divisible frames and active-sector gate.
 for h,w in ((1,1),(15,19),(32,32),(99,113),(240,320)):
  for kind in ('random','flat','gradient'):
   u=(rng.random((h,w,3)) if kind=='random' else np.full((h,w,3),.51) if kind=='flat' else np.broadcast_to(np.linspace(0,1,w)[None,:,None],(h,w,3))).astype(np.float32)
   u=np.ascontiguousarray(u)
   measured=negpy_core.textured_anchor(u,[(0.,False,1.,False)]*3,(8,.05,.05),5.)
   expected=np.clip(.46+.2*(measured-.46),.34,.58)
   check(f'meter/{h}x{w}/{kind}',abs(lib.negpy_meter(u,w,h)-expected),2e-14)
 # Full spectral density -> normalized boundary -> original NegPy -> linear AdobeRGB.
 for stock in ('kodak_portra_400','kodak_ektar_100','negs_harman_phoenix_200'):
  profile=a.root/'engine/spektra-core/src/main/assets/spektra/profiles'/f'{stock}.json'
  source=json.loads(profile.read_text())['data'];curves=np.array(source['density_curves'],np.float32)
  density=np.ascontiguousarray(curves);normalized=np.empty_like(density)
  for key,mode in MODES.items():
   got=np.empty_like(density);status=lib.negpy_spectral(str(profile).encode(),mode.encode(),density,len(density),normalized,got);assert status==0,(stock,mode)
   check(f'{stock}/{key}/spectral-original',np.max(np.abs(got-reference(key,normalized[None])[0])),1.2e-7)
   # Stock's own equal-exposure axis must not acquire an orange-mask cast.
   check(f'{stock}/{key}/stock-neutral',np.ptp(got,axis=-1).max(),.002)
 # Whole pipeline and dependencies. Include automatic frame context, all output spaces,
 # positive EV direction, explicit CMY correction, paper bypass, and tiled export.
 scene=np.ascontiguousarray(.015+.7*gradient[::4,::4],np.float32)
 for mode in MODES.values():
  base=render(scene,mode)
  check(mode+'/finite',float(not np.isfinite(base).all()),0)
  check(mode+'/paper-bypass',np.max(np.abs(base-render(scene,mode,paper='kodak_2383'))),0)
  bright=render(scene,mode,exposure=1)
  assert bright.mean()>base.mean(),(mode,'EV direction')
  altered=render(scene,mode,cyan=.3);assert np.max(np.abs(base-altered))>.005,(mode,'CMY inactive')
  encoded=render(scene,mode,encode=1)
  check(mode+'/one-adobe-gamma',np.max(np.abs(encoded-np.maximum(base,0)**(1/2.19921875))),2e-7)
  preview=render(scene,mode,preview=scene.shape[1])
  check(mode+'/same-size-preview',np.max(np.abs(preview-base)),2e-6)
  lib.spk_set_band_render_limits(1,scene.shape[1]*16)
  try:
   before=lib.spk_band_render_bands();banded=render(scene,mode)
   assert lib.spk_band_render_bands()>before,(mode,'band path was not exercised')
  finally:lib.spk_set_band_render_limits(0,0)
  check(mode+'/banded-export',np.max(np.abs(banded-base)),2e-6)
  for cs in range(6):
   got=render(scene,mode,cs=cs);check(f'{mode}/space-{cs}',float(not np.isfinite(got).all()),0)
  bw=render(scene,mode,stock='negs_ilford_hp5_plus_6p5min');check(mode+'/BW-neutral',np.ptp(bw,axis=-1).max(),1e-5)
  np.save(a.output/f'{mode}-render.npy',base)
  Image.fromarray(np.uint8(np.clip(base,0,1)**(1/2.19921875)*255)).save(a.output/f'{mode}-pipeline.png')
 # Actual linear ProPhoto photograph: film stage -> measured density -> NegPy
 # oracle, versus the complete SpektraFilm route (no intermediate JPEG or paper).
 import imagecodecs
 photograph=imagecodecs.tiff_decode((a.fixtures/'test/portrait_leaves_32bit_linear_prophoto_rgb.tif').read_bytes())
 step=max(1,max(photograph.shape[:2])//192);photograph=np.ascontiguousarray(photograph[::step,::step,:3],np.float32)
 density=np.empty_like(photograph);assets=a.root/'engine/spektra-core/src/main/assets/spektra'
 assert lib.scanner_film_density(str(assets).encode(),photograph,photograph.shape[1],photograph.shape[0],b'kodak_portra_400',density)==0
 for key,mode in MODES.items():
  normalized=np.empty_like(density);spectral=np.empty_like(density)
  assert lib.negpy_spectral(str(assets/'profiles/kodak_portra_400.json').encode(),mode.encode(),density,density.size//3,normalized,spectral)==0
  expected=reference(key,normalized)
  actual=render(photograph,mode,autoSetup=False)
  check(key+'/photograph-complete-engine-vs-original',np.max(np.abs(actual-expected)),2e-6)
  Image.fromarray(np.uint8(np.clip(actual,0,1)**(1/2.19921875)*255)).save(a.output/f'{key}-portrait-complete.png')
 # Preserve an actual baseline comparison payload for separate old-engine build.
 noritsu=render(scene,'noritsu-ls600');np.save(a.output/'noritsu-current.npy',noritsu);np.save(a.output/'scene.npy',scene)
 report={'oracle':'unmodified NegPy 95003af / negpy_core','cases':len(results),'checks':results,'note':'Parity at equivalent normalized inputs; spectral calibration is a documented SpektraFilm adaptation. No physical-scanner validation.'}
 (a.output/'verification.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps({'cases':len(results),'largest_curve_error':max(r['error'] for r in results if r['tolerance']==1.2e-7),'status':'PASS'}))
if __name__=='__main__':main()
