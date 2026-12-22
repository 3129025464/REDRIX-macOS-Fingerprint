#!/usr/bin/env python3
"""Build the REDRIX EC identity reader for the Intel macOS test EFI."""
import argparse, os, plistlib, shutil, struct, subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
for name in ['sdk','ld','out']:p.add_argument('--'+name,required=True,type=Path)
a=p.parse_args();r=Path(__file__).resolve().parent
pl=plistlib.loads((r/'Info.plist').read_bytes());version=pl['CFBundleVersion']
out=a.out.resolve();out.mkdir(exist_ok=True,parents=True);env=dict(os.environ,TMPDIR=str(out))
exe=out/'RedrixFingerprint.kext/Contents/MacOS/RedrixFingerprint';exe.parent.mkdir(exist_ok=True,parents=True)
common=['-target','x86_64-apple-macos11','-mkernel','-ffreestanding','-fno-stack-protector','-mno-red-zone','-fno-common','-Os','-DKERNEL','-DKERNEL_PRIVATE','-DDRIVER_PRIVATE','-DAPPLE','-DNeXT','-D__MACOSX__','-I'+str(a.sdk/'Headers'),'-I'+str(a.sdk/'Headers/IOKit'),'-I'+str(r),'-Wno-inconsistent-missing-override']
objs=[]
for file in ('RedrixFingerprint.cpp','rx_fp_protocol.c','kmod-info.c'):
    cxx=file.endswith('.cpp');flags=['-std=c++17','-fapple-kext','-fno-exceptions','-fno-rtti','-fno-threadsafe-statics','-fno-sized-deallocation','-mllvm','-disable-atexit-based-global-dtor-lowering'] if cxx else ['-std=c11']
    if file=='kmod-info.c':flags+=['-DREDRIX_BUNDLE_ID=local.redrix.Fingerprint',f'-DREDRIX_BUNDLE_VERSION="{version}"']
    obj=out/(file+'.o');subprocess.run(['clang++-19' if cxx else 'clang-19',*common,*flags,'-c',r/file,'-o',obj],check=True,env=env);objs.append(obj)
subprocess.run([a.ld,'-arch','x86_64','-kext','-platform_version','macos','11.0','11.0','-no_uuid','-o',exe,*objs,a.sdk/'Library/universal/libkmod.a'],check=True,env=env)
assert struct.unpack_from('<4I',exe.read_bytes())[:2]==(0xfeedfacf,0x01000007) and struct.unpack_from('<I',exe.read_bytes(),12)==(11,)
assert pl['CFBundleIdentifier']=='local.redrix.Fingerprint' and version==pl['CFBundleShortVersionString'] and pl['CFBundleExecutable']==exe.name
shutil.copyfile(r/'Info.plist',exe.parents[1]/'Info.plist');nm=subprocess.check_output(['llvm-nm-19',exe],text=True)
assert ' D _kmod_info' in nm and ' T _rx_fp_identify' in nm and ' T _rx_fp_crs' in nm
undefined=subprocess.check_output(['llvm-nm-19','-u',exe],text=True);assert not any(s in undefined for s in ['_rx_fp_','___cxa_atexit','__ZdlPvm','___dso_handle'])
print('x86_64 MH_KEXT_BUNDLE, verified kmod/identifier/protocol linkage:',exe)
