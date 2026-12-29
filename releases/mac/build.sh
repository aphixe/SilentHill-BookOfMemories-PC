#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
tc=${ATIV_MAC_TOOLCHAIN:-$HOME/BookOfMemories-Private/toolchain-arm64}
export ATIV_MAC_TOOLCHAIN="$tc"
[[ $(uname -sm) == "Darwin arm64" ]] || { echo "Build on Apple Silicon"; exit 1; }
[[ -x .venv/bin/python ]] || python3 -m venv .venv
.venv/bin/python -c 'import sys; assert sys.version_info >= (3,11), "Python 3.11+ required"'
.venv/bin/python -m pip install --disable-pip-version-check -r requirements.txt
bash runtime/platform/macos/setup-toolchain.sh
.venv/bin/python dev/sh-bom/test_centered_hud.py
.venv/bin/python dev/sh-bom/test_hud_editor.py
.venv/bin/python dev/sh-bom/test_cursor_pickup.py
.venv/bin/python dev/sh-bom/test_content.py
.venv/bin/python dev/sh-bom/test_mac_setup.py
version=$(.venv/bin/python - <<'PYVER'
from pathlib import Path
import re, sys
sys.path.insert(0, "releases")
from build_release import check
bad = check()
if bad:
    sys.exit("Private or oversized tracked files: " + ", ".join(bad))
versions = [tuple(map(int,m.groups())) for f in Path("releases").glob("RELEASE-NOTES-*.md")
            if (m := re.fullmatch(r"RELEASE-NOTES-v(\d+)\.(\d+)\.(\d+)\.md", f.name))]
print(".".join(map(str, max(versions))))
PYVER
)
build_id="v$version"
if [[ "$version" == 0.3.47 ]]; then build_id="$build_id-mac.5"; fi
mkdir -p releases/out
stage=$(mktemp -d "$PWD/releases/out/setup.XXXXXX")
clang -std=c11 -Wall -Wextra -Werror dev/sh-bom/test_mac_adaptive.c -o "$stage/test_mac_adaptive"
"$stage/test_mac_adaptive"
app="$stage/Book of Memories.app"
bin="$app/Contents/MacOS"
res="$app/Contents/Resources"
mkdir -p "$bin" "$res"
.venv/bin/python releases/build_app.py --mac-program "$build_id" "$bin/Book" "$tc"
cp "$tc/SDL3/lib/libSDL3.0.dylib" "$bin/"
cp assets/brand/install-banner.png "$res/InstallBanner.png"
cp assets/brand/book-of-memories-macos.png "$res/AppIcon.png"
source="$res/source"
mkdir -p "$source"/{toolchain,vendor,releases/mac}
git ls-files -z decrypt/nidmap.tsv runtime recompiler pipeline third_party packs/PCSE00011 packs/PCSB00115 assets LICENSE THIRD_PARTY.md ':!assets/brand/install-banner.png' ':!assets/brand/book-of-memories-macos.png' | tar -cf - --null -T - | tar -xf - -C "$source"
cp runtime/ui/book_adaptive.h "$source/runtime/ui/"
cp releases/{prepared_content.py,make_portable.py,default-settings.ini,textures.py,hd_delta.py} "$source/releases/"
cp releases/mac/install.py "$source/releases/mac/"
echo "$build_id" > "$source/version.txt"
cp -R "$tc"/{SDL3,spirv-cross,ffmpeg} "$source/toolchain/"
cp -R .venv/lib/python*/site-packages/{capstone,capstone-*.dist-info} "$source/vendor/"
find "$source/vendor" -name '*.pyc' -delete
mkdir "$stage/icons"
for n in 16 32 64 128 256 512 1024; do
  sips -z "$n" "$n" "$res/AppIcon.png" --out "$stage/icons/$n.png" >/dev/null
done
.venv/bin/python - "$stage/icons" "$res/App.icns" <<'PYICNS'
import struct
import sys
from pathlib import Path

icons, output = map(Path, sys.argv[1:])
sizes = {b"icp4": 16, b"icp5": 32, b"ic11": 32, b"ic12": 64, b"ic07": 128,
         b"ic08": 256, b"ic13": 256, b"ic09": 512, b"ic14": 512, b"ic10": 1024}
chunks = []
for kind, size in sizes.items():
    png = (icons / f"{size}.png").read_bytes()
    chunks.append(struct.pack(">4sI", kind, len(png) + 8) + png)
output.write_bytes(struct.pack(">4sI", b"icns", 8 + sum(map(len, chunks))) + b"".join(chunks))
PYICNS
cat > "$app/Contents/Info.plist" <<PLIST
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>Book</string>
<key>CFBundleIdentifier</key><string>com.aphixe.bom.setup</string>
<key>CFBundleIconFile</key><string>App.icns</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleVersion</key><string>$version</string>
<key>CFBundleShortVersionString</key><string>$version</string>
<key>LSMinimumSystemVersion</key><string>13.0</string>
</dict></plist>
PLIST
.venv/bin/python releases/mac/embed.py "$app"
codesign -fs - "$bin/libSDL3.0.dylib"
codesign -fs - "$app"
codesign --verify --deep --strict "$app"
.venv/bin/python dev/sh-bom/test_installer_region.py "$bin/Book"
.venv/bin/python dev/sh-bom/test_mac_shaders.py "$bin/Book"
env -i PATH=/no-python "$bin/python" -c 'import sys, subprocess, capstone, hd_delta; subprocess.run([sys.executable, "-c", "import tomllib, zipfile"],check=True); print("offline")' | grep -x offline
name=Book-of-Memories-Mac-Setup-$build_id.zip
ditto -c -k --keepParent "$app" "$stage/$name"
mv "$stage/$name" releases/out/
(cd releases/out && shasum -a 256 "$name" > "$name.sha256")
(cd releases/out && shasum -a 256 -c "$name.sha256")
echo "Installer: $PWD/releases/out/$name"
echo "$app"
