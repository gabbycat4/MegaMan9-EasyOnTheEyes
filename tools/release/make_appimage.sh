#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds Mega Man 9, Easy on the Eyes, and packs it as an AppImage.
#
#   bash tools/release/make_appimage.sh            (test: local-<commit>)
#   bash tools/release/make_appimage.sh v1.0.0     (a release)
#
# Writes MegaMan9-EasyOnTheEyes-x86_64.AppImage in this folder (Recomp AppImage
# Builder runs this). Your WAD and key are read to build and are never packed;
# the script looks for both inside the finished package and stops if it finds them.
# Other places:  MM9_WAD=... MM9_KEY=... MM9_WORK=... bash tools/release/make_appimage.sh
# MM9_NO_BUILD=1 packs the game as it was built last.
#
# It runs on systems as new as this one: CachyOS, Arch, the latest Fedora.
#   sudo pacman -S --needed patchelf binutils curl python
set -euo pipefail
cd "$(dirname "$0")/../.."
version="${1:-local-$(git describe --tags --always --dirty)}"
out=MegaMan9-EasyOnTheEyes-x86_64.AppImage
wad="${MM9_WAD:-../Megaman9recomp/Mega Man 9.wad}"
key="${MM9_KEY:-../Megaman9recomp/Windows/wii-common-key.bin}"
work="${MM9_WORK:-../MegaMan9_work/linux}"

for t in patchelf strip ldd curl python3; do
    command -v "$t" >/dev/null || { echo "missing: $t (sudo pacman -S --needed patchelf binutils curl python)" >&2; exit 1; }
done
[ ! -e "$out" ] || { echo "$out already exists; move it aside first." >&2; exit 1; }
if [ -z "${MM9_NO_BUILD:-}" ]; then
    for f in "$wad" "$key"; do [ -f "$f" ] || { echo "not found: $f" >&2; exit 1; }; done
    python3 tools/build_linux.py --wad "$wad" --key "$key" --work "$work"
fi
work="$(cd "$work" && pwd)"
[ -x "$work/play/Mega Man 9" ] || { echo "The game is not built yet." >&2; exit 1; }

# Everything made here stays in the work folder, outside of git.
pack="$work/appimage"; app="$pack/AppDir"; game="$app/game"; doc="$app/usr/share/doc/megaman9-eote"
mkdir -p "$pack"
[ ! -d "$app" ] || rm -rf "$app"
mkdir -p "$game/lib" "$doc"
# Only these five: nothing else from the play folder can slip in.
cp "$work/play/Mega Man 9" "$work/play/game.ini" "$work/play/libgcnllr-native-gx.so" "$work/play/librecomp_compression_core.so" "$game/"
cp -R "$work/play/assets" "$game/"

# The libraries the game needs, except those that belong to the system: the C and C++
# runtime, graphics drivers, window system and sound.
system='^(ld-linux.*|linux-vdso.*|lib(c|m|dl|rt|pthread|util|resolv|stdc\+\+|gcc_s|GL|GLX|OpenGL|EGL|GLESv2|GLdispatch|vulkan|drm|gbm|X.*|xcb.*|xkb.*|wayland.*|asound|pulse.*|pipewire.*|jack|dbus.*|udev|systemd|glib.*|gobject.*|pcre2.*|z))\.so'
python3 - "$game" "$system" <<'P'
import pathlib, re, shutil, subprocess, sys
game, system = pathlib.Path(sys.argv[1]), re.compile(sys.argv[2])
own = {p.name for p in game.iterdir()}
todo = [game / 'Mega Man 9', game / 'libgcnllr-native-gx.so', game / 'librecomp_compression_core.so']
seen, missing = set(), []
while todo:
    for line in subprocess.run(['ldd', str(todo.pop())], capture_output=True, text=True).stdout.splitlines():
        m = re.match(r'\s*(\S+) => (.+?)(?: \(0x[0-9a-f]+\))?$', line)
        if not m or m[1] in seen or m[1] in own or '/' in m[1] or system.match(m[1]):
            continue
        seen.add(m[1])
        if 'not found' in m[2]:
            missing.append(m[1]); continue
        shutil.copy2(pathlib.Path(m[2]).resolve(), game / 'lib' / m[1]); todo.append(pathlib.Path(m[2]))
if missing:
    sys.exit('Libraries not found: ' + ', '.join(missing))
print('Packed libraries: ' + ', '.join(sorted(seen)))
P
chmod -R u+w "$game"
for f in "$game"/lib/*.so* "$game"/*.so; do strip --strip-unneeded "$f"; done
strip "$game/Mega Man 9"
for f in "$game"/lib/*.so*; do patchelf --set-rpath '$ORIGIN' "$f"; done
for f in "$game/Mega Man 9" "$game"/*.so; do patchelf --set-rpath '$ORIGIN:$ORIGIN/lib' "$f"; done

# Licences, and where the source is (GPL-3.0-or-later).
[ ! -d "$work/build/licenses" ] || cp -R "$work/build/licenses" "$doc/"
cp LICENSE "$doc/LICENSE"; cp LICENSING.md "$doc/"
# The notices of everything that is built in or packed beside the game.
mkdir -p "$doc/licenses/third-party"
(cd wiillr/LICENSES/third-party && for d in */; do case "$d" in mingw*|winpthreads*) ;; *) cp -R "$d" "$doc/licenses/third-party/" ;; esac; done)
(cd wiillr && find external third_party -maxdepth 4 \( -iname 'LICENSE*' -o -iname 'COPYING*' -o -iname 'NOTICE*' \) -type f) | while read -r f; do
    mkdir -p "$doc/licenses/wiillr/$(dirname "$f")"; cp "wiillr/$f" "$doc/licenses/wiillr/$f"; done
for n in harfbuzz graphite sqlite zstd brotli libpng freetype2 bzip2 xxhash fmt abseil-cpp sdl3; do
    [ ! -d "/usr/share/licenses/$n" ] || cp -RL "/usr/share/licenses/$n" "$doc/licenses/third-party/$n-system"; done
cat > "$doc/SOURCE.txt" <<T
Mega Man 9, Easy on the Eyes $version
Built from commit $(git rev-parse HEAD)
Source: https://github.com/gabbycat4/MegaMan9-EasyOnTheEyes
Based on: https://github.com/mstan/MegaMan9Recomp and its engine wiillr
GPL-3.0-or-later. No WAD, key, save or NAND backup is in this file.
T
cp packaging/linux/AppRun packaging/linux/megaman9-eote.desktop packaging/linux/megaman9-eote.png "$app/"
ln -s megaman9-eote.png "$app/.DirIcon"
chmod -R a+rX "$app"; chmod +x "$app/AppRun" "$game/Mega Man 9"

# The last look: no private file, no key, no piece of the WAD, no name of this computer's user.
WAD="$wad" KEY="$key" python3 - "$app" "$HOME" <<'P'
import os, pathlib, sys
app, home = pathlib.Path(sys.argv[1]), sys.argv[2].encode()
bad = []
def read(name):
    p = pathlib.Path(os.environ[name]); return p.read_bytes() if p.is_file() else b''
key, wad = read('KEY'), read('WAD')
if not key or not wad: print('Note: without WAD and key beside it, the package cannot be compared with them.')
if len(key) in (0x400, 0x21000400): key = key[-0x400:][0x114:0x124]
pieces = [p for p in (wad[i:i + 32] for i in range(0x1000, len(wad) - 32, max(1, len(wad) // 3000))) if len(set(p)) > 12]
for f in sorted(p for p in app.rglob('*') if p.is_file() and not p.is_symlink()):
    d = f.read_bytes(); name = f.name.lower()
    if name.endswith(('.wad', '.key', '.bin', '.app', '.state', '.log', '.cfg', '.tik', '.tmd')): bad.append(f'{f}: a private kind of file')
    if len(key) == 16 and (key in d or key[::-1] in d or key.hex().encode() in d.lower()): bad.append(f'{f}: THE KEY')
    if any(p in d for p in pieces): bad.append(f'{f}: a piece of the WAD')
    if len(home) > 6 and home in d: bad.append(f'{f}: this user\'s folder name')
if bad: sys.exit('STOPPED, this must not go out:\n' + '\n'.join(bad))
print('Checked: no key, no WAD, no private files inside.')
P

tool="$pack/appimagetool"
[ -x "$tool" ] || { curl -fsSL -o "$tool.new" https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage; chmod +x "$tool.new"; mv "$tool.new" "$tool"; }
ARCH=x86_64 "$tool" --appimage-extract-and-run "$app" "$out"
sha256sum "$out" > "$out.sha256"
echo
echo "Built: $(pwd)/$out ($version), $(du -h "$out" | cut -f1)"
echo "glibc needed: $(objdump -T "$game/Mega Man 9" "$game"/*.so "$game"/lib/*.so* 2>/dev/null | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1)"
