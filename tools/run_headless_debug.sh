#!/bin/bash
# Headless run of the client with a time limit; under lldb (backtrace on a crash) when DBG=1.
# usage: [DBG=1] [DATA=<data folder>] tools/run_headless_debug.sh <seconds> [args...]
SECS=${1:-30}; shift
M="$(cd "$(dirname "$0")/.." && pwd)"
cd "${DATA:-$M/../run}"
export SDL_VIDEODRIVER=offscreen DXVK_WSI_DRIVER=SDL3 VK_DRIVER_FILES=$M/deps/vk/icd.d/lvp_icd.json
export DXVK_LOG_PATH=$M/build DXVK_SHADER_CACHE_PATH=$M/build DXVK_LOG_LEVEL=warn FF_AUDIO_BACKEND=null
export DYLD_LIBRARY_PATH=$M/deps/vk/lib
if [ -n "${DBG:-}" ]; then
  lldb -b -o run -k "bt 30" -k quit -- $M/build/Neuz "$@" 2>&1 & pid=$!
else
  $M/build/Neuz "$@" 2>&1 & pid=$!
fi
s=0; while kill -0 $pid 2>/dev/null && [ $s -lt $SECS ]; do /bin/sleep 1; s=$((s+1)); done
if kill -0 $pid 2>/dev/null; then echo "[run] still running after ${s}s -> stopping"; pkill -KILL -f "$M/build/Neuz" 2>/dev/null; kill $pid 2>/dev/null
else wait $pid; echo "[run] exited with code $? after ${s}s"; fi
