#!/usr/bin/env bash
# Stage one Linux build containing Britannia Relit and its in-game World Builder.
set -euo pipefail
src=$(cd "$(dirname "$0")/.." && pwd)
build=${BUILD_DIR:-"$src/../build-editor"}
deps=${DEPS_DIR:-"$src/../deps"}
out=${1:-"$src/../builds/relit"}
mkdir -p "$out"
out=$(realpath "$out")
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
name=BritanniaRelit-Linux-x86_64
dest="$stage/$name"
mkdir -p "$dest"/{lib,data,licenses}
install -m 755 "$build/exult" "$dest/exult"
strip --strip-unneeded "$dest/exult"
for marker in 'Opened World Builder in' 'Player library' 'Group select   M'; do
    if ! grep -aFq "$marker" "$dest/exult"; then
        echo 'Rebuild exult with the integrated World Builder before packaging.' >&2
        exit 1
    fi
done
for lib in libSDL3.so.0 libvorbis.so.0.4.9 libvorbisfile.so.3.3.8; do
    install -m 755 "$deps/prefix/lib64/$lib" "$dest/lib/$lib"
done
patchelf --set-rpath '$ORIGIN/lib' "$dest/exult"
patchelf --set-rpath '$ORIGIN' "$dest/lib/libvorbisfile.so.3.3.8"
ldd "$dest/exult" > "$stage/dependencies"
if grep -E 'not found|/deps/prefix/' "$stage/dependencies"; then exit 1; fi
cp "$src/COPYING" "$dest/licenses/"
cp "$deps/prefix/share/licenses/SDL3/LICENSE.txt" "$dest/licenses/SDL3.txt"
cp "$deps/src/vorbis/COPYING" "$dest/licenses/Vorbis.txt"
# expack can write next to the input list in an out-of-tree build.
for archive in exult exult_bg exult_si; do
    file="$build/data/$archive.flx"
    if [[ ! -f "$file" ]]; then file="$src/data/$archive.flx"; fi
    cp "$file" "$dest/data/"
done
cp "$src"/data/{midisfx,relitsfx,relitsfxsi,bgactions,siactions}.flx "$dest/data/"
cp "$src"/data/{Liberation*.ttf,Liberation-LICENSE.txt,respawn.txt,townsfolk.txt,hd_lights.txt} "$dest/data/"
for folder in frame luts relit_sounds; do
    (cd "$src/data"; find "$folder" -type f \( -name '*.png' -o -name '*.cube' -o -name '*.ogg' -o -name 'LICENSE.txt' \) -exec cp --parents '{}' "$dest/data/" \;)
done
cat > "$dest/BritanniaRelit" <<'LAUNCH'
#!/usr/bin/env bash
set -euo pipefail
here=$(dirname "$(realpath "$0")")
data="${XDG_DATA_HOME:-$HOME/.local/share}"
state="$data/BritanniaRelit"
if [[ ! -s "$state/relit.cfg" && -s "$data/Relit-WorldBuilder/relit.cfg" ]]; then
    state="$data/Relit-WorldBuilder"
fi
cfg="$state/relit.cfg"
mkdir -p "$state"/{saves,gamedat,patch}
if [[ ! -s "$cfg" ]]; then
    if [[ $# -ne 1 || ! -d "$1" ]]; then
        echo "First launch requires ./$(basename "$0") /full/path/to/ULTIMA7"
        exit 1
    fi
    game=$(realpath "$1")
    if ! find "$game" -mindepth 2 -maxdepth 2 -iname shapes.vga -print -quit | grep -q .; then
        echo 'Select the game directory containing STATIC/SHAPES.VGA.'
        exit 1
    fi
    xml_path() { printf '%s' "$1" | sed 's/\&/\&amp;/g;s/</\&lt;/g;s/>/\&gt;/g'; }
    cat > "$cfg" <<XML
<config>
 <disk>
  <data_path>data</data_path>
  <game><blackgate>
   <path>$(xml_path "$game")</path>
   <gamedat_path>$(xml_path "$state")/gamedat</gamedat_path>
   <savegame_path>$(xml_path "$state")/saves</savegame_path>
   <patch>$(xml_path "$state")/patch</patch>
  </blackgate></game>
 </disk>
 <gameplay><skip_splash>yes</skip_splash></gameplay>
 <video>
  <fullscreen>no</fullscreen>
  <display><width>1024</width><height>768</height></display>
  <game><width>320</width><height>200</height></game>
  <scale>2</scale>
 </video>
</config>
XML
fi
cd "$here"
exec ./exult -c "$cfg" --fov
LAUNCH
chmod +x "$dest/BritanniaRelit"
cat > "$dest/README.txt" <<'INFO'
Britannia Relit with World Builder   /   Linux x86_64 test build
First run in this directory
    ./BritanniaRelit "/full/path/to/ULTIMA7"
Use your own Black Gate directory containing STATIC.
Later runs use ./BritanniaRelit

Play The Black Gate
Choose Start New Game or Journey Onward. In game, press Ctrl+L or choose
World Manager from the game menu. Import a .world file or load one from
your library. Click a layer to toggle visibility. Original Black Gate
removes the overlay. Save your game to keep the current world and layer
visibility. The source world stays unchanged.

Create and test worlds
Choose World Builder under Journey Onward on the Black Gate menu.
W opens World Manager. Create a world or open Project & share to import.
Ctrl+S makes a dated copy. K opens Layers. Pause freezes the simulation.
I samples items. Shift-drag paints props. Shift+G changes snap spacing.
M selects a group. Click items to toggle, drag to select, Shift-drag to add.
Ctrl+D duplicates. R rotates. Enter places. U browses prefabs.
F1 shows shortcuts. Shift+F8 switches between play and editing.

Use Open folder to share your .world files.

Settings and saves live under $XDG_DATA_HOME/BritanniaRelit or
~/.local/share/BritanniaRelit. Existing Relit-WorldBuilder setups are
reused if present and there is no BritanniaRelit setup yet.
The shared library is under saves/WorldBuilder/worlds.
Game saves and editor test saves are separate.

Requires Linux with glibc, libstdc++, libpng16, freetype, zlib, libogg,
a graphical session and a desktop file portal or Zenity for file dialogs.
See licenses/ and data/Liberation-LICENSE.txt. Sound credits and conditions
for noncommercial use are in data/relit_sounds/LICENSE.txt.
INFO
tar -C "$stage" -czf "$stage/$name.tar.gz" "$name"
mv "$stage/$name.tar.gz" "$out/"
(cd "$out"; sha256sum "$name.tar.gz" > "$name.sha256")
echo "$out/$name.tar.gz"
