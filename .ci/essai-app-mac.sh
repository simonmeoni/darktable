#!/bin/bash
#
# Try the app from the DMG as a user would get it: without homebrew, on a real
# RAW file. Everything worth looking at lands in $RUNNER_TEMP/essai.
#
# Needs RUNNER_TEMP, SRC_DIR and INSTALL_PREFIX.

set -ex -o pipefail

out="$RUNNER_TEMP/essai"
raw="$SRC_DIR/src/tests/integration/images/mire1.cr2"
mkdir -p "$RUNNER_TEMP/mnt" "$RUNNER_TEMP/photos" "$out"

hdiutil attach -nobrowse -readonly -mountpoint "$RUNNER_TEMP/mnt" "$INSTALL_PREFIX"/*.dmg
cp -R "$RUNNER_TEMP/mnt/Retouche.app" "$RUNNER_TEMP/"
bin="$RUNNER_TEMP/Retouche.app/Contents/MacOS"

# a library missing from the bundle would otherwise be found in homebrew
prefix=$(brew --prefix)
sudo mv "$prefix" /opt/homebrew-hidden
# the workflow steps that come next need its tools again
trap 'sudo mv /opt/homebrew-hidden "$prefix"' EXIT

# darktable exits with 1 after --version, so check what it prints
{ "$bin/darktable" --version || true; } | tee "$out/version.txt"
grep -q '^darktable 5' "$out/version.txt"

cp "$raw" "$RUNNER_TEMP/photos/photo.cr2"
before=$(shasum -a 256 "$RUNNER_TEMP/photos/photo.cr2")

"$bin/darktable-cli" "$RUNNER_TEMP/photos/photo.cr2" "$out/export.jpg" --width 1200 \
  --core --disable-opencl --configdir "$RUNNER_TEMP/c1" --cachedir "$RUNNER_TEMP/k1"
test -s "$out/export.jpg"

# no --configdir here: the default directories are what is being checked. The
# welcome screen is skipped because it waits for a click

# the app then drives itself (src/gui/app/app_probe.h). It draws its whole
# window in these files, so a runner with a small screen changes nothing.
# "cairo on": the photo is otherwise in a layer of macOS that they miss
cat > "$RUNNER_TEMP/essai.txt" <<END
ready
show grid
ready
cairo on
sleep 1
ready
font app-selection-title
font app-export
font app-all-photos
capture $out/grille.png
show photo
tool retouche
ready
sleep 1
font app-title-retouche
capture $out/photo-retouche.png
press 0.85 0.2
ready
sleep 1
capture $out/photo-corrigee.png
cairo off
sleep 1
ready
state
END
"$bin/darktable" "$RUNNER_TEMP/photos/photo.cr2" --disable-opencl \
  --conf ui/show_welcome_screen=FALSE --conf app/probe="$RUNNER_TEMP/essai.txt" \
  -d control > "$out/app.log" 2>&1 &
pid=$!
sleep 60
for _ in $(seq 60); do
  if grep -q '^\[app\] state' "$out/app.log" || ! kill -0 "$pid"; then break; fi
  sleep 2
done
screencapture -x "$out/ecran.png" || true
kill -0 "$pid"
grep 'startup took' "$out/app.log" || { kill -9 "$pid"; exit 1; }
if ! grep '^\[app\] state' "$out/app.log" | tee "$out/etat.json" \
     | grep -q '"view":"photo".*"retouche":{"open":true[^}]*"count":1' \
   || ! test -s "$out/grille.png" || ! test -s "$out/photo-retouche.png" \
   || ! test -s "$out/photo-corrigee.png"; then
  kill -9 "$pid"
  exit 1
fi
# the font macOS really gave for our texts
grep -E "^\[app\] font |\[app\] font '" "$out/app.log" | tee "$out/polices.txt" || true
# one or two colors in the middle: the photo is not in the picture
colors=$(sed -n 's/.*photo-retouche\.png .*center: \([0-9]*\) colors.*/\1/p' "$out/app.log")
if [ "${colors:-0}" -lt 50 ]; then
  echo "no photo in photo-retouche.png: ${colors:-0} colors"
  kill -9 "$pid"
  exit 1
fi
# darktable ignores SIGTERM here
kill -9 "$pid"

ls -d "$HOME"/.config/* "$HOME"/.cache/* | tee "$out/dossiers.txt"
test -f "$HOME/.config/darktable-retouche/library.db"
test -d "$HOME/.cache/darktable-retouche"
test ! -e "$HOME/.config/darktable"
test ! -e "$HOME/.cache/darktable"
test ! -e "$HOME/.local/share/darktable"

test "$before" = "$(shasum -a 256 "$RUNNER_TEMP/photos/photo.cr2")"
