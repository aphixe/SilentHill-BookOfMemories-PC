#!/usr/bin/env bash
# Package the matching build_app.py Linux setup with a supplied x86-64 Type 2 runtime.
set -euo pipefail
version=${1:?Pass a release tag such as v0.3.48}
runtime=$(realpath "${2:?Pass the path to runtime-x86_64}")
[[ $version =~ ^v[0-9]+[.][0-9]+[.][0-9]+$ ]]
repo=$(cd "$(dirname "$0")/.." && pwd)
out=$(realpath "${3:-$repo/releases/out}")
setup=SilentHillBoM-Linux-Setup-$version
name=SilentHillBoM-$version-x86_64.AppImage
cd "$out"
sha256sum -c "$setup.sha256"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/AppDir"
install -m755 "$runtime" "$work/$name"
install -m755 "$setup" "$work/AppDir/setup"
cd "$work"
cp "$repo/assets/brand/png/icon-256.png" AppDir/shbom.png
ln -s shbom.png AppDir/.DirIcon
cat > AppDir/shbom.desktop <<'EOF'
[Desktop Entry]
Type=Application
Name=Silent Hill Book of Memories
Exec=AppRun
Icon=shbom
Categories=Game;
Terminal=false
EOF
echo "$version" >AppDir/version
cat > AppDir/AppRun <<'EOF'
#!/bin/sh
set -eu
root="${XDG_DATA_HOME:-$HOME/.local/share}/Silent Hill Book of Memories"
launcher="$root/Silent Hill Book of Memories"
case "${1:-}" in
 --install|--target|--check-compatibility|--root) exec "$APPDIR/setup" "$@" ;;
esac
if [ -x "$launcher" ] && grep -Fqx "$(cat "$APPDIR/version")" "$root/Game/build-version.txt" 2>/dev/null; then
 exec "$launcher" "$@"
fi
exec "$APPDIR/setup" --target "$root" "$@"
EOF
chmod +x AppDir/AppRun
mksquashfs AppDir image -noappend -all-root -no-progress -processors 4 -noD
cat image >> "$name"
./"$name" --appimage-offset
sha256sum "$name" > "$name.sha256"
cp "$name" "$name.sha256" "$out/"