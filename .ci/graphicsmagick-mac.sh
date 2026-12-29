#!/bin/bash
#
# Rebuild Homebrew's GraphicsMagick so that it can be bundled in the app: with
# its image coders inside the library instead of modules in Homebrew's folder.
#
# Only the recipe is downloaded, and changed in a local tap. `brew edit` would
# clone the whole of homebrew-core for it: 1.5 GB, five minutes of a Mac runner.

export HOMEBREW_NO_INSTALL_UPGRADE=1
# the uninstall below must not take the dependencies with it
export HOMEBREW_NO_AUTOREMOVE=1

recipe=https://raw.githubusercontent.com/Homebrew/homebrew-core/HEAD/Formula/g/graphicsmagick.rb
name=local/gm/graphicsmagick

from_recipe() {
  local file
  brew tap-new --no-git local/gm > /dev/null &&
  file="$(brew --repository local/gm)/Formula/graphicsmagick.rb" &&
  curl -fsSL --retry 3 "$recipe" -o "$file.tmp" &&
  sed 's/--with-modules/--disable-installed/' "$file.tmp" > "$file" &&
  rm "$file.tmp" &&
  grep -q -- --disable-installed "$file" &&
  brew trust --formula "$name" &&
  brew uninstall --ignore-dependencies graphicsmagick &&
  brew install --build-from-source --quiet "$name"
}

from_homebrew_core() {
  local file
  brew untap --force local/gm || true
  export HOMEBREW_NO_INSTALL_FROM_API=1
  brew developer on &&
  file=$(brew edit --quiet --print-path graphicsmagick) &&
  sed 's/--with-modules/--disable-installed/' "$file" > gm_formula.tmp &&
  mv gm_formula.tmp "$file" &&
  brew reinstall --build-from-source --force --quiet graphicsmagick
}

if ! from_recipe; then
  echo "::warning::GraphicsMagick : recette seule refusée, catalogue complet utilisé"
  from_homebrew_core || exit 1
fi
