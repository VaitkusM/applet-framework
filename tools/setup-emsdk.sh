#!/usr/bin/env bash
# Install the Emscripten SDK version pinned in emsdk-version.txt.
#
#   tools/setup-emsdk.sh [install-dir]      (default: ~/emsdk)
#
# Afterwards run `source tools/env.sh` in every shell that builds for the web.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
version="$(tr -d '[:space:]' < "$root/emsdk-version.txt")"
dir="${1:-$HOME/emsdk}"

if [ ! -d "$dir" ]; then
  git clone --depth 1 https://github.com/emscripten-core/emsdk.git "$dir"
else
  git -C "$dir" pull --ff-only || true
fi
"$dir/emsdk" install "$version"
"$dir/emsdk" activate "$version"
echo "Emscripten $version is ready in $dir. Now run: source tools/env.sh"
