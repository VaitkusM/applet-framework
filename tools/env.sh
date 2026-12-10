# Source this file to put the Emscripten SDK on PATH:   source tools/env.sh
# It looks in $EMSDK, then ~/emsdk (see tools/setup-emsdk.sh).
_af_emsdk="${EMSDK:-$HOME/emsdk}"
if [ -f "$_af_emsdk/emsdk_env.sh" ]; then
  EMSDK_QUIET=1 . "$_af_emsdk/emsdk_env.sh" > /dev/null 2>&1
else
  echo "Emscripten SDK not found in $_af_emsdk; run tools/setup-emsdk.sh" >&2
fi
unset _af_emsdk
