#!/bin/bash
#
# Everything needed to work on the app, on Linux (cloud session) and on a Mac.
# Written for the bash 3.2 of macOS.
#
#   app/atelier.sh preparer         libraries, submodules
#   app/atelier.sh compiler         only what changed
#   app/atelier.sh voir [step ...]  drives the app and takes pictures: app/voir.py
#   app/atelier.sh tester name ...  tests whose name contains name; "tout": all
#   app/atelier.sh essayer          for the user, on a Mac: update, build, open

set -e -o pipefail

cd "$(dirname "$0")/.."
src=$PWD
build="$src/build"
mac=
[ "$(uname -s)" = Darwin ] && mac=1

stop() { printf 'Arrêt : %s\n' "$*" >&2; exit 1; }

if [ "$mac" ]; then
  xcode-select -p > /dev/null 2>&1 ||
    stop "il manque les outils d'Apple. Lance : xcode-select --install"
  for brew in /opt/homebrew/bin/brew /usr/local/bin/brew; do
    [ -x "$brew" ] && break
  done
  [ -x "$brew" ] || stop "il manque Homebrew : https://brew.sh"
  prefix=$("$brew" --prefix)
  # tools from conda, MacPorts and the like must not end up in the build
  export PATH="$prefix/bin:$prefix/sbin:/usr/bin:/bin:/usr/sbin:/sbin"
  unset CFLAGS CXXFLAGS CPPFLAGS LDFLAGS CPATH LIBRARY_PATH PKG_CONFIG_PATH CMAKE_PREFIX_PATH
  export CC=cc CXX=c++
  # that of the libraries of Homebrew
  MACOSX_DEPLOYMENT_TARGET=$(sw_vers -productVersion | cut -d. -f1).0
  export MACOSX_DEPLOYMENT_TARGET
  # run from where it is installed, as the app of the DMG is made
  bin="$build/inst/bin/darktable"
else
  bin="$build/bin/darktable"
fi

linux_packages="build-essential cmake ccache ninja-build gdb git gettext intltool perl po4a
  xsltproc appstream-util desktop-file-utils python3-jsonschema libxml2-utils libsaxon-java
  xvfb xdotool imagemagick exiv2 libimage-exiftool-perl bc
  libarchive-dev libatk1.0-dev libavif-dev libcairo2-dev libcmocka-dev libcolord-dev
  libcolord-gtk-dev libcups2-dev libcurl4-gnutls-dev libexiv2-dev libgdk-pixbuf-2.0-dev
  libglib2.0-dev libgmic-dev libgphoto2-dev libgraphicsmagick1-dev libgtk-3-dev libheif-dev
  libjpeg-dev libjson-glib-dev liblcms2-dev liblensfun-dev liblua5.4-dev libopencv-calib3d-dev
  libopencv-core-dev libopencv-features2d-dev libopencv-flann-dev libopencv-imgproc-dev
  libopenexr-dev libopenjp2-7-dev libosmgpsmap-1.0-dev libpango1.0-dev libpng-dev
  libportmidi-dev libpotrace-dev libpugixml-dev libraw-dev librsvg2-dev libsdl2-dev
  libsecret-1-dev libsqlite3-dev libtiff5-dev libwayland-bin libwayland-dev libwebp-dev
  libx11-dev libxml2-dev"

preparer() {
  if [ "$mac" ]; then
    export HOMEBREW_NO_INSTALL_UPGRADE=1
    brew bundle check --no-upgrade --file .ci/Brewfile > /dev/null 2>&1 ||
      brew bundle --no-upgrade --file .ci/Brewfile ||
      echo "Une bibliothèque a échoué, on continue."
  elif ! dpkg -s $linux_packages > /dev/null 2>&1; then
    local sudo=
    [ "$(id -u)" = 0 ] || sudo=sudo
    $sudo apt-get update -q
    $sudo env DEBIAN_FRONTEND=noninteractive apt-get install -y -q $linux_packages
  fi
  if git submodule status | grep -v tests/integration | grep -q '^[-+]'; then
    git submodule update --init $(git submodule status | awk '{ print $2 }' | grep -v tests/integration)
  fi
  # only the pictures of these tests, 95 MB instead of 1 GB
  if git submodule status src/tests/integration | grep -q '^[-+]'; then
    git -c 'submodule.src/tests/integration.update=!f() { git sparse-checkout set --no-cone /images/ && git checkout -f -q "$1"; }; f' \
      submodule update --init --depth 1 --filter=blob:none src/tests/integration
  fi
}

compiler() {
  if [ ! -f "$build/build.ninja" ]; then
    preparer
    if [ "$mac" ]; then
      local ai=ON
      brew list --versions onnxruntime > /dev/null || ai=OFF
      # GraphicsMagick would have to be rebuilt in the Homebrew of the user
      cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$build/inst" -DBINARY_PACKAGE_BUILD=ON \
        -DUSE_GRAPHICSMAGICK=OFF -DUSE_IMAGEMAGICK=ON -DUSE_AI=$ai
    else
      # for the unit tests alone: the cmocka and gcc of Ubuntu 24.04 refuse some
      # of those of darktable
      mkdir -p "$build"
      cat > "$build/cc.sh" <<'END'
#!/bin/bash
case "$*" in
  *unittests/*) exec ccache "$@" -include setjmp.h -Wno-error=maybe-uninitialized ;;
esac
exec ccache "$@"
END
      chmod +x "$build/cc.sh"
      cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DCMAKE_INSTALL_PREFIX="$build/inst" -DBINARY_PACKAGE_BUILD=ON -DBUILD_TESTING=ON \
        -DCMAKE_C_COMPILER_LAUNCHER="$build/cc.sh" -DCMAKE_CXX_COMPILER_LAUNCHER=ccache
    fi
  fi
  cmake --build "$build"
  if [ "$mac" ]; then cmake --install "$build" > /dev/null; fi
}

tester() {
  [ $# -gt 0 ] || stop "donne un nom de test, ou « tout »."
  [ ! "$mac" ] || stop "les tests d'interface demandent Linux. Sur Mac : voir."
  compiler
  local failed=0
  if [ "$*" = tout ]; then
    (cd "$build" && ctest --output-on-failure -j3) || failed=1
    python3 src/tests/gui/run.py || failed=1
  else
    (cd "$build" && ctest --output-on-failure -j3 -R "$(echo "$*" | tr ' ' '|')") || failed=1
    if ls src/tests/gui/test_*.py | grep -qE "$(echo "$*" | tr ' ' '|')"; then
      python3 src/tests/gui/run.py "$@" || failed=1
    fi
  fi
  return $failed
}

essayer() {
  [ "$mac" ] || stop "« essayer » est pour le Mac de l'utilisateur. Ici : voir."
  # its own library and settings: the installed app is left alone
  local config="$HOME/.config/darktable-retouche-essai"
  local cache="$HOME/.cache/darktable-retouche-essai"
  if pgrep -f "$bin --configdir" > /dev/null; then
    stop "la version d'essai est ouverte. Quitte-la d'abord, puis recommence."
  fi
  if [ "$(git branch --show-current)" = app/socle ] && [ -z "$(git status --porcelain -uno)" ]; then
    git pull --ff-only origin app/socle
    preparer
  else
    echo "Modifications en cours ou autre branche : rien n'est téléchargé."
  fi
  compiler
  mkdir -p "$config" "$cache"
  nohup "$bin" --configdir "$config" --cachedir "$cache" > "$build/essai.log" 2>&1 &
  echo "Version $(git log -1 --format='%h, %s') ouverte. Journal : $build/essai.log"
}

command=$1
[ $# -eq 0 ] || shift
case "$command" in
  preparer | compiler | tester | essayer) "$command" "$@" ;;
  voir)
    # not "compiler &&": a build that fails would no longer stop here
    compiler
    python3 app/voir.py --darktable "$bin" "$@"
    ;;
  *) sed -n '3,11s/^# \{0,1\}//p' "$0"; exit 1 ;;
esac
