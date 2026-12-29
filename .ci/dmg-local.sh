#!/bin/bash
#
# Build the DMG of a published version on one's own Mac, when GitHub has no free
# Mac runner. Written for the bash 3.2 of macOS.
#
#   bash dmg-local.sh [tag]
#
# Works in ~/retouche-build. Unlike .github/workflows/app-dmg.yml, it uses
# ImageMagick as 2_build_hb_darktable_default.sh does: GraphicsMagick would have
# to be rebuilt in the Homebrew of the user.

set -e -o pipefail

tag=${1:-app-v1.1}
repo=https://github.com/simonmeoni/darktable
work="$HOME/retouche-build"
src="$work/src"
log="$work/journal.txt"

step() { printf '\n\033[1m== %s\033[0m\n' "$*"; }
stop() { printf '\n\033[1;31mArrêt : %s\033[0m\n' "$*" >&2; exit 1; }

[ "$(uname -s)" = Darwin ] || stop "ce script se lance sur un Mac."
xcode-select -p > /dev/null 2>&1 ||
  stop "il manque les outils d'Apple. Lance : xcode-select --install
puis recommence quand l'installation est finie."

for brew in /opt/homebrew/bin/brew /usr/local/bin/brew; do
  [ -x "$brew" ] && break
done
[ -x "$brew" ] || stop "il manque Homebrew. Installe-le depuis https://brew.sh puis recommence."
prefix=$("$brew" --prefix)

[ ! -d /Volumes/Retouche ] ||
  stop "un disque « Retouche » est déjà ouvert. Éjecte-le dans le Finder puis recommence."
free=$(df -g "$HOME" | awk 'NR == 2 { print $4 }')
[ "$free" -ge 15 ] || stop "il faut 15 Go libres, il en reste $free."

# tools from conda, MacPorts and the like must not end up in the build
export PATH="$prefix/bin:$prefix/sbin:/usr/bin:/bin:/usr/sbin:/sbin"
unset CFLAGS CXXFLAGS CPPFLAGS LDFLAGS CPATH LIBRARY_PATH PKG_CONFIG_PATH CMAKE_PREFIX_PATH
export CC=cc CXX=c++
# the libraries of Homebrew are made for the macOS of this Mac, not for older ones
MACOSX_DEPLOYMENT_TARGET=$(sw_vers -productVersion | cut -d. -f1).0
export MACOSX_DEPLOYMENT_TARGET

mkdir -p "$work"
exec > >(tee "$log") 2>&1
trap 'printf "\nÉchec. Le détail est dans %s\n" "$log"' ERR
caffeinate -i -w $$ &

step "1/5 Code de la version $tag"
if [ ! -d "$src/.git" ]; then
  # all the history: the version in the file name comes from git describe
  git clone --filter=blob:none --no-checkout "$repo" "$src"
fi
cd "$src"
git fetch --tags origin
git checkout --detach "$tag"
git submodule init
git config submodule.src/tests/integration.update none
git submodule update

step "2/5 Bibliothèques (Homebrew)"
export HOMEBREW_NO_INSTALL_UPGRADE=1
# one library that fails is not always needed: cmake decides below
brew bundle --no-upgrade --file .ci/Brewfile || echo "Une bibliothèque a échoué, on continue."

step "3/5 Compilation"
ai=ON
if ! brew list --versions onnxruntime; then
  echo "onnxruntime manque : app sans Sujet ni Objet"
  ai=OFF
fi
cmake -S "$src" -B "$src/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$src/build/macosx" -DBINARY_PACKAGE_BUILD=ON \
  -DBUILD_CURVE_TOOLS=ON -DBUILD_NOISE_TOOLS=ON \
  -DUSE_GRAPHICSMAGICK=OFF -DUSE_IMAGEMAGICK=ON -DUSE_AI=$ai
cmake --build "$src/build"
cmake --install "$src/build" > /dev/null

step "4/5 Fabrication du DMG"
echo "Si macOS demande l'accès au Finder, clique sur Autoriser."
rm -rf "$src/build/macosx/package"
rm -f "$src"/build/macosx/*.dmg
./packaging/macosx/3_make_hb_darktable_package.sh
./packaging/macosx/4_make_hb_darktable_dmg.sh

step "5/5 Vérification"
app="$src/build/macosx/package/Retouche.app/Contents"
# darktable exits with 1 after --version, so check what it prints
version=$("$app/MacOS/darktable" --version || true)
echo "$version" | grep '^darktable 5' || stop "l'app fabriquée ne démarre pas."
# such an app works here and not on a Mac without Homebrew
left=$(find "$app/MacOS" "$app/Resources/lib" -type f -exec otool -L {} + 2> /dev/null |
  grep compatibility | grep -c "$prefix/" || true)
if [ "$left" != 0 ]; then
  echo "Attention : $left liens vers Homebrew restent dans l'app. Elle marchera ici, peut-être pas sur un autre Mac."
fi

dmg=$(ls "$src"/build/macosx/*.dmg)
mv "$dmg" "$work/"
dmg="$work/$(basename "$dmg")"
open -R "$dmg"

step "Terminé : $dmg"
echo "Essaie l'app, puis pour la mettre sur GitHub, glisse le DMG dans"
echo "« Attach binaries » sur cette page, et clique sur « Update release » :"
echo "$repo/releases/edit/$tag"
