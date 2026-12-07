#!/usr/bin/env python3
"""Independently qualify X-Trans against the SHA-pinned original LibRaw TU.

Build the existing host regressions first. Original signed left shifts run as
C++20 (defined modulo semantics); production retains its audited C++17 rewrite.
All ASan/UBSan flags are inherited. No production decoder algorithm is altered.
"""
from pathlib import Path
import subprocess,shlex,os,json,hashlib,shutil,argparse,tarfile
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--host-build',type=Path,required=True)
parser.add_argument('--archive',type=Path,required=True)
parser.add_argument('--work',type=Path,required=True)
parser.add_argument('--output',type=Path,required=True)
a=parser.parse_args();repo=Path(__file__).resolve().parents[3];build=a.host_build.resolve();w=a.work.resolve();w.mkdir(parents=True,exist_ok=True);evidence=a.output.resolve();evidence.mkdir(parents=True,exist_ok=True)
assert hashlib.sha256(a.archive.read_bytes()).hexdigest()=='de86b035655accff8d4010f1a221fdf50d353cb7b1422ba26f14a0db92612cfa','Original archive hash differs'
with tarfile.open(a.archive) as tf:
 member=next(v for v in tf.getmembers()if v.name.endswith('/src/demosaic/xtrans_demosaic.cpp'))
 (evidence/'original-xtrans.cpp').write_bytes(tf.extractfile(member).read())
def opts(target):
 out=[]
 for l in (build/f'CMakeFiles/{target}.dir/flags.make').read_text().splitlines():
  if l.startswith(('CXX_DEFINES =','CXX_INCLUDES =','CXX_FLAGS =')):out+=shlex.split(l.split('=',1)[1])
 return out
flags=opts('sfraw_host_libraw');source=Path(next(v[2:]for v in flags if v.startswith('-I')));original=w/'source/src/demosaic/xtrans_demosaic.cpp';original.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(evidence/'original-xtrans.cpp',original)
for name in ['internal','libraw']:
 p=w/'source'/name
 if not p.exists():p.symlink_to(source/name,target_is_directory=True)
 else:assert p.resolve()==(source/name).resolve(),'Use an empty work directory for a different source tree'
obj=w/'xtrans_demosaic.cpp.o';subprocess.run(['/usr/bin/c++',*[v for v in flags if not v.startswith('-std=')],'-std=c++20','-c',str(original),'-o',str(obj)],check=True)
archive=w/'reference-libraw.a';shutil.copyfile(build/'libsfraw_host_libraw.a',archive);subprocess.run(['ar','r',str(archive),str(obj)],check=True)
test=(repo/'native-android/lib/libraw/src/test/host/test_raw_precision_contract.cpp').read_text();test=test.replace('#include <algorithm>','#include <algorithm>\n#include <fstream>\n#include <cstdlib>');needle='''  const spectrafilm::DecodeResult xtransResult = decode(xtrans);''';assert needle in test;test=test.replace(needle,needle+'''
  if(const char* path=std::getenv("SFRAW_XTRANS_DUMP")) {
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(xtransResult.rgb.data()),xtransResult.rgb.size()*sizeof(float));
  }
''');cpp=w/'test.cpp';cpp.write_text(test);tobj=w/'test.o';subprocess.run(['/usr/bin/c++',*opts('sfraw_raw_precision_contract_test'),'-c',str(cpp),'-o',str(tobj)],check=True)
base=shlex.split((build/'CMakeFiles/sfraw_raw_precision_contract_test.dir/link.txt').read_text());first=next(i for i,v in enumerate(base)if v.endswith('.o'));base[first]=str(tobj);results={}
for label,lib in [('production',build/'libsfraw_host_libraw.a'),('original-cxx20',archive)]:
 cmd=[str(lib)if v=='libsfraw_host_libraw.a'else v for v in base];cmd[cmd.index('-o')+1]=str(w/label);subprocess.run(cmd,cwd=build,check=True)
 env={**os.environ,'SFRAW_XTRANS_DUMP':str(w/(label+'.f32')),'ASAN_OPTIONS':'abort_on_error=1:detect_leaks=1','UBSAN_OPTIONS':'halt_on_error=1:print_stacktrace=1'}
 with(evidence/('xtrans-'+label+'.log')).open('w')as f:status=subprocess.run([str(w/label)],env=env,stdout=f,stderr=subprocess.STDOUT).returncode
 data=(w/(label+'.f32')).read_bytes();results[label]={'return_code':status,'bytes':len(data),'sha256':hashlib.sha256(data).hexdigest(),'failures':[s for s in(evidence/('xtrans-'+label+'.log')).read_text().splitlines()if s.startswith('FAIL')]}
assert results['production']['sha256']==results['original-cxx20']['sha256'],'X-Trans differs from original code'
for run in results.values():
 assert run['return_code']==0 or run['return_code']==1 and run['failures'] and all(s.startswith('FAIL defined X-Trans index arithmetic') for s in run['failures']),run
fixture=json.loads((repo/'native-android/tools/parity/fixtures/xtrans_gcc14_glibc241.json').read_text())
assert results['production']['sha256']==fixture['float32_rgb_sha256'],'Qualified reference pixels changed'
assert results['production']['bytes']==fixture['float32_rgb_bytes']
results['byte_identical']=True;results['scope']='Same full RGB output with the original official xtrans_interpolate TU, compiled as C++20 so signed left shifts have defined modulo semantics. Production remains C++17 with audited patch 0024. ASan/UBSan enabled on both. Other decoder objects, test source and wrapper held identical.'
(evidence/'xtrans-upstream-comparison.json').write_text(json.dumps(results,indent=2)+'\n');print(json.dumps(results,indent=2))
