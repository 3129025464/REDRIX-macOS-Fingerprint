#!/usr/bin/env python3
"""Register an explicitly selected fingerprint probe in a staged REDRIX EFI copy."""
import argparse, os, plistlib, shutil, tempfile
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('efi',type=Path,help='staged EFI directory containing OC/config.plist')
p.add_argument('--bundle',type=Path,required=True,help='built RedrixFingerprint.kext directory')
args=p.parse_args();efi=args.efi.resolve()
name='RedrixFingerprint';bundle=name+'.kext';src=args.bundle.resolve()
config=efi/'OC/config.plist';dest=efi/'OC/Kexts'/bundle
if not config.is_file() or not dest.parent.is_dir():
    p.error('select a staged EFI directory with OC/config.plist and OC/Kexts')
if not (src/'Contents/Info.plist').is_file() or not (src/'Contents/MacOS'/name).is_file():
    p.error('--bundle must contain a built RedrixFingerprint.kext')
meta=plistlib.loads((src/'Contents/Info.plist').read_bytes())
if meta.get('CFBundleIdentifier')!='local.redrix.Fingerprint' or meta.get('CFBundleExecutable')!=name:
    p.error('--bundle has an unexpected identifier or executable')
cfg=plistlib.loads(config.read_bytes())
items=cfg.get('Kernel',{}).get('Add')
if not isinstance(items,list):p.error('config.plist must have a Kernel/Add list')
entries=[x for x in items if x['BundlePath']==bundle]
if len(entries)>1: p.error('duplicate fingerprint entries')
record=dict(Arch='x86_64',BundlePath=bundle,Comment='REDRIX GSPI1 sensor identity',Enabled=True,ExecutablePath='Contents/MacOS/'+name,MaxKernel='',MinKernel='25.0.0',PlistPath='Contents/Info.plist')
backup=config.with_name('config.before-fingerprint.plist')
if not backup.exists():
    with backup.open('xb') as f:f.write(config.read_bytes())
if dest.exists():
    for f in ('Contents/Info.plist','Contents/MacOS/'+name):
        if (dest/f).read_bytes()!=(src/f).read_bytes():p.error('another fingerprint build is present at '+str(dest))
else:
    with tempfile.TemporaryDirectory(dir=dest.parent) as w:
        tmp=Path(w)/bundle;shutil.copytree(src,tmp);tmp.rename(dest)
if entries:entries[0].update(record)
else:items.append(record)
with tempfile.NamedTemporaryFile(dir=config.parent,delete=False,suffix='.tmp') as f:
    f.write(plistlib.dumps(cfg,sort_keys=False));f.flush();os.fsync(f.fileno());stage=Path(f.name)
try:os.replace(stage,config)
finally:stage.unlink(missing_ok=True)
print('Fingerprint probe enabled in staged configuration:',config,'; original configuration:',backup)
