#!/usr/bin/env python3
"""Independent physical-OD reference. Run in the colour-science 0.4.7 oracle.
No code or constants imported from the C++ receiver/normalization implementation.
"""
import argparse,json
from pathlib import Path
import numpy as np
import colour
ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[2]);ap.add_argument('--output',type=Path,required=True);a=ap.parse_args();a.output.mkdir(parents=True,exist_ok=True)
assets=a.root/'engine/spektra-core/src/main/assets/spektra'
provenance=json.loads((assets/'negpy/PROVENANCE.json').read_text());span=float(provenance['profiles']['frontier']['parameters'][-1])
shape=colour.SpectralShape(380,780,5)
spd=colour.SDS_ILLUMINANTS['D50'].copy().align(shape).values
cmf=colour.MSDS_CMFS['CIE 1931 2 Degree Standard Observer'].copy().align(shape).values
normalization=np.sum(spd*cmf[:,1]);white=colour.XYZ_to_xy((spd@cmf)/normalization)
# SpektraFilm adapts from the integrated 380-780nm D50 white, not the rounded
# tabulated D50 chromaticity. Mixing those whites changes dark-floor references.
reports=[]
for stock in ['kodak_portra_400','kodak_ektar_100','negs_harman_phoenix_200','negs_ilford_hp5_plus_6p5min']:
 d=json.loads((assets/'profiles'/f'{stock}.json').read_text())['data']
 base=np.asarray(d['base_density'],np.float32).astype(np.float64);dye=np.asarray(d['channel_density'],np.float32).astype(np.float64)
 axis=np.asarray(d['log_exposure'],np.float32).astype(np.float64);curves=np.asarray(d['density_curves'],np.float32).astype(np.float64)
 def dye_at(exposure):return np.stack([np.interp(exposure,axis,curves[:,c]) for c in range(3)],-1)
 def spectral(cm):
  density=base+np.asarray(cm,np.float64)@dye.T
  transmission=np.nan_to_num(10.**(-density),nan=0.)
  xyz=(transmission*spd)@cmf/normalization
  rgb=colour.XYZ_to_RGB(xyz,'Adobe RGB (1998)',illuminant=white,chromatic_adaptation_transform='CAT02',apply_cctf_encoding=False)
  return np.log10(np.maximum(np.asarray(rgb,np.float32),np.float32(1e-6))).astype(np.float32)
 exposures=np.linspace(-2,2,513);density=np.ascontiguousarray(dye_at(exposures),np.float32)
 # Add optical headroom outside the sensor-white helper's clipped meter domain.
 density=np.vstack([density,np.array([[-1,-1,-1],[-.5,-.5,-.5],[6,6,6]],np.float32)])
 mid=spectral(dye_at(0.));logs=spectral(density)
 expected=.46+(logs[:,1].astype(np.float64)-float(mid[1]))/span
 gamma=abs(float(spectral(dye_at(.15))[1])-float(spectral(dye_at(-.15))[1]))/.3
 np.savez(a.output/f'{stock}.npz',density=density,green_log=logs[:,1],expected_green=expected,reference_green=mid[1],physical_span=span)
 reports.append({'stock':stock,'physical_normalization_span':span,'stock_green_gamma':gamma,'wrong_979_span':gamma*span,'unintended_979_contrast_multiplier':1/gamma,'above_white_samples':int(np.sum(logs[:,1]>0))})
(a.output/'physical-reference.json').write_text(json.dumps({'oracle':'colour-science '+colour.__version__,'working_space':'Adobe RGB (1998), CAT02 from D50','profiles':reports},indent=2)+'\n')
print(json.dumps(reports,indent=2))
