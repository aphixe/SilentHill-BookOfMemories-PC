"""Package the build machine's arm64 python.org runtime for offline use."""
from pathlib import Path
import subprocess
import sys
import zipfile

def run(*args):
    subprocess.run(args, check=True)

app = Path(sys.argv[1])
res = app / 'Contents/Resources'
bin_dir = app / 'Contents/MacOS'
extensions = res / 'extensions'
extensions.mkdir()
base = Path(sys.base_prefix)
version = f'python{sys.version_info.major}.{sys.version_info.minor}'
stdlib = base / 'lib' / version
if not (base / 'Python').is_file():
    sys.exit('Build with a python.org framework installation of Python 3.11+.')
lib = bin_dir / 'libpython.dylib'
run('lipo',base/'Python','-thin','arm64','-output',lib)
run('install_name_tool','-id','@executable_path/libpython.dylib',lib)
run('codesign','-fs','-',lib)
run('clang','-arch','arm64','-mmacosx-version-min=13.0','-I',base/'include'/version,
    'releases/mac/python_main.c',lib,'-o',bin_dir/'python')
run('codesign','-fs','-',bin_dir/'python')
with zipfile.ZipFile(res/'python.zip','w') as z:
    for f in sorted(stdlib.rglob('*.py')):
        rel = f.relative_to(stdlib)
        if rel.parts[0] not in ('site-packages','test','idlelib','tkinter','ensurepip','venv','turtledemo'):
            z.write(f,rel)
    z.write(stdlib/'LICENSE.txt','LICENSE.txt')
for src in (stdlib/'lib-dynload').glob('*.so'):
    # Only ship modules linked exclusively to macOS system libraries.
    lines = subprocess.check_output(['otool','-arch','arm64','-L',src],text=True).splitlines()[1:]
    if any(not line.strip().startswith(('/usr/lib/', '/System/Library/')) for line in lines):
        continue
    dst = extensions/src.name
    run('lipo',src,'-thin','arm64','-output',dst)
    run('codesign','-s','-', '-f', dst)
run(bin_dir/'python','-c','import ctypes, hashlib, zipfile, tomllib, subprocess, capstone, hd_delta; print("Embedded Python OK")')
