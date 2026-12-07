#!/usr/bin/env python3
"""Rebuild real Lensfun + static dependencies, offline from pinned bundled sources.

Requires Linux x86_64, Python >=3.12, NDK 28.2.13676358, CMake >=3.22,
Meson 1.10.0, Ninja >=1.13, make, pkg-config, a host C/C++ toolchain.
No source downloads or fabricated optics fallbacks are used.
"""
from pathlib import Path
import argparse,subprocess,os,tarfile,json,hashlib,shutil
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--ndk',type=Path,required=True)
parser.add_argument('--work',type=Path,required=True)
parser.add_argument('--cmake',default='cmake')
parser.add_argument('--meson',default='meson')
parser.add_argument('--ninja',default='ninja')
a=parser.parse_args()
module=Path(__file__).resolve().parents[2]/'lib/lensfun'
vendor=module/'vendor';work=a.work.resolve();src=work/'src';build=work/'build';prefix=work/'android'
for d in (src,build,prefix):d.mkdir(parents=True,exist_ok=True)
ndk=a.ndk.resolve();bin=ndk/'toolchains/llvm/prebuilt/linux-x86_64/bin'
cmake=str(Path(shutil.which(a.cmake) or a.cmake).resolve());meson=str(Path(shutil.which(a.meson) or a.meson).resolve());ninja=str(Path(shutil.which(a.ninja) or a.ninja).resolve())
lock=json.loads((vendor/'sources.json').read_text())
for entry in lock['sources']:
 archive=vendor/entry['file']
 if hashlib.sha256(archive.read_bytes()).hexdigest()!=entry['sha256']:raise SystemExit('Source checksum mismatch: '+str(archive))
 with tarfile.open(archive) as tf:
  root=tf.getnames()[0].split('/')[0]
  if not (src/root).exists():tf.extractall(src,filter='data')
# GLib's declared gettext fallback is supplied offline from its exact pinned commit.
proxy=next(src.glob('proxy-libintl-*'));dest=src/'glib-2.84.2/subprojects/proxy-libintl'
if not dest.exists():shutil.copytree(proxy,dest)
env={**os.environ,'CC':str(bin/'aarch64-linux-android24-clang'),'CXX':str(bin/'aarch64-linux-android24-clang++'),'AR':str(bin/'llvm-ar'),'RANLIB':str(bin/'llvm-ranlib'),'STRIP':str(bin/'llvm-strip'),'CFLAGS':'-O2 -fPIC -ffunction-sections -fdata-sections','CXXFLAGS':'-O2 -fPIC -ffunction-sections -fdata-sections','CPPFLAGS':f'-I{prefix}/include','LDFLAGS':f'-L{prefix}/lib -Wl,-z,max-page-size=16384','PKG_CONFIG_LIBDIR':str(prefix/'lib/pkgconfig'),'PKG_CONFIG_PATH':str(prefix/'lib/pkgconfig'),'PATH':str(Path(ninja).parent)+':'+os.environ['PATH']}
def run(args,cwd=None):
 print('RUN',*map(str,args),flush=True);subprocess.run(list(map(str,args)),cwd=cwd,env=env,check=True)
for name,opts in [('libiconv-1.18',['--disable-nls']),('libffi-3.5.2',['--disable-docs','--disable-multi-os-directory','--enable-portable-binary'])]:
 if (prefix/'lib'/('libiconv.a' if 'iconv' in name else 'libffi.a')).exists():continue
 d=build/name;d.mkdir(exist_ok=True)
 run([src/name/'configure','--host=aarch64-linux-android',f'--prefix={prefix}','--enable-static','--disable-shared','--with-pic',*opts],d)
 run(['make','-j4'],d);run(['make','install'],d)
d=build/'pcre2'
if not (prefix/'lib/libpcre2-8.a').exists():
 run([cmake,'-S',src/'pcre2-10.46','-B',d,f'-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake','-DANDROID_ABI=arm64-v8a','-DANDROID_PLATFORM=android-24','-DCMAKE_BUILD_TYPE=Release',f'-DCMAKE_INSTALL_PREFIX={prefix}','-DBUILD_SHARED_LIBS=OFF','-DCMAKE_POSITION_INDEPENDENT_CODE=ON','-DPCRE2_BUILD_TESTS=OFF','-DPCRE2_BUILD_PCRE2GREP=OFF','-DPCRE2_SUPPORT_JIT=OFF','-DPCRE2_SUPPORT_UNICODE=ON'])
 run([cmake,'--build',d,'-j4']);run([cmake,'--install',d])
cross=work/'android-cross.ini';cross.write_text(f'''[binaries]
c = '{env['CC']}'
cpp = '{env['CXX']}'
ar = '{env['AR']}'
strip = '{env['STRIP']}'
pkg-config = 'pkg-config'
[host_machine]
system = 'android'
cpu_family = 'aarch64'
cpu = 'armv8-a'
endian = 'little'
[properties]
needs_exe_wrapper = true
[built-in options]
c_args = ['-O2','-fPIC','-ffunction-sections','-fdata-sections','-I{prefix}/include']
cpp_args = ['-O2','-fPIC','-ffunction-sections','-fdata-sections','-I{prefix}/include']
c_link_args = ['-L{prefix}/lib','-Wl,-z,max-page-size=16384']
cpp_link_args = ['-L{prefix}/lib','-Wl,-z,max-page-size=16384']
''')
d=build/'glib'
if not (d/'build.ninja').exists():
 run([meson,'setup',d,src/'glib-2.84.2',f'--cross-file={cross}','--default-library=static','--buildtype=release',f'--prefix={prefix}','-Dtests=false','-Dinstalled_tests=false','-Dnls=disabled','-Dintrospection=disabled','-Dselinux=disabled','-Dlibmount=disabled','-Dsysprof=disabled','-Dman-pages=disabled','-Ddocumentation=false','--wrap-mode=nodownload','-Dlibelf=disabled','-Dglib_debug=disabled'])
run([ninja,'-C',d,'-j4','glib/libglib-2.0.a','subprojects/proxy-libintl/libintl.a'])

lf=next(src.glob('lensfun-*'));out=build/'lensfun'
run([cmake,'-S',Path(__file__).resolve().parent,'-B',out,
 f'-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake',
 '-DANDROID_ABI=arm64-v8a','-DANDROID_PLATFORM=android-24','-DANDROID_STL=c++_shared',
 '-DCMAKE_BUILD_TYPE=Release',f'-DLENSFUN_SOURCE={lf}',f'-DGLIB_SOURCE={src}/glib-2.84.2',
 f'-DGLIB_BUILD={build}/glib',f'-DDEPS_PREFIX={prefix}'])
run([cmake,'--build',out,'-j4'])
target=vendor/'android/arm64-v8a/liblensfun.so';target.parent.mkdir(parents=True,exist_ok=True)
shutil.copyfile(out/'liblensfun.so',target)
target.chmod(0o644)
shutil.copyfile(out/'lensfun.h',module/'src/main/cpp/vendor/lensfun.h')
provenance={'abi':'arm64-v8a','api':24,'ndk':(ndk/'source.properties').read_text(),
 'compiler':subprocess.check_output([str(bin/'aarch64-linux-android24-clang'),'--version'],text=True),
 'meson':subprocess.check_output([meson,'--version'],text=True).strip(),
 'ninja':subprocess.check_output([ninja,'--version'],text=True).strip(),
 'sources':lock['sources'],'library_sha256':hashlib.sha256(target.read_bytes()).hexdigest(),
 'configuration':'Original Lensfun 0.3.4; GLib static release, NLS disabled; shared NDK STL; 16 KiB ELF pages; no fast-math; scalar ARM64 routines'}
(vendor/'android/build-provenance.json').write_text(json.dumps(provenance,indent=2)+'\n')
print('Built:',target,provenance['library_sha256'])
