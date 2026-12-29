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
mkdir -p releases/out/objmac
obj=releases/out/objmac
im=third_party/imgui
flags=(-arch arm64 -mmacosx-version-min=13.0 -O2 -std=c++17 -I"$im" -I"$im/backends" -Ithird_party/stb -I"$tc/SDL3/include" "-DAPP_VERSION=\"v$version\"")
objs=()
for src in "$im"/imgui{,_draw,_widgets,_tables}.cpp "$im"/backends/imgui_impl_sdl{3,renderer3}.cpp releases/app/{app,platform_linux}.cpp; do
  o="$obj/${src##*/}.o"
  objs+=("$o")
  opt=()
  if [[ $src == *platform_linux.cpp ]]; then opt=(-x objective-c++); fi
  if [[ $src == releases/* || $src -nt $o || $im/imgui.h -nt $o ]]; then
    clang++ "${flags[@]}" ${opt[@]+"${opt[@]}"} -c "$src" -o "$o"
  fi
done
stage=$(mktemp -d "$PWD/releases/out/setup.XXXXXX")
app="$stage/Book of Memories.app"
bin="$app/Contents/MacOS"
res="$app/Contents/Resources"
mkdir -p "$bin" "$res"
clang++ "${flags[@]}" "${objs[@]}" -framework AppKit -lz -L"$tc/SDL3/lib" -lSDL3 -Wl,-rpath,@executable_path -o "$bin/Book"
cp "$tc/SDL3/lib/libSDL3.0.dylib" "$bin/"
source="$res/source"
mkdir -p "$source"/{toolchain,vendor,releases/mac}
git ls-files -z decrypt/nidmap.tsv runtime recompiler pipeline third_party packs/PCSE00011 packs/PCSB00115 assets LICENSE THIRD_PARTY.md | tar -cf - --null -T - | tar -xf - -C "$source"
cp releases/{prepared_content.py,make_portable.py,default-settings.ini,textures.py,hd_delta.py} "$source/releases/"
cp releases/mac/install.py "$source/releases/mac/"
echo "v$version" > "$source/version.txt"
cp -R "$tc"/{SDL3,spirv-cross,ffmpeg} "$source/toolchain/"
cp -R .venv/lib/python*/site-packages/{capstone,capstone-*.dist-info} "$source/vendor/"
find "$source/vendor" -name '*.pyc' -delete
mkdir "$stage/App.iconset"
for n in 16 32 128 256 512; do
  cp "assets/brand/png/icon-$n.png" "$stage/App.iconset/icon_${n}x$n.png"
  cp "assets/brand/png/icon-$((n*2)).png" "$stage/App.iconset/icon_${n}x$n@2x.png"
done
iconutil -c icns "$stage/App.iconset" -o "$res/App.icns"
cat > "$app/Contents/Info.plist" <<PLIST
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>Book</string>
<key>CFBundleIdentifier</key><string>com.aphixe.bom.setup</string>
<key>CFBundleIconFile</key><string>App</string>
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
env -i PATH=/no-python "$bin/python" -c 'import sys, subprocess, capstone, hd_delta; subprocess.run([sys.executable, "-c", "import tomllib, zipfile"],check=True); print("offline")' | grep -x offline
name=Book-of-Memories-Mac-Setup-v$version.zip
ditto -c -k --keepParent "$app" "$stage/$name"
mv "$stage/$name" releases/out/
(cd releases/out && shasum -a 256 "$name" > "$name.sha256")
(cd releases/out && shasum -a 256 -c "$name.sha256")
echo "Installer: $PWD/releases/out/$name"
echo "$app"
