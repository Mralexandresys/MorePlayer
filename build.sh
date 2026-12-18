#!/usr/bin/env bash
# Usage: ./build.sh <debug|release> [--sdk-root <path>] [--summary]
# Builds the dedicated-server plugin with Windows MSBuild (from WSL).
set -euo pipefail

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SDK_ROOT="$DIR/StarRupture-Plugin-SDK"
KIND=""; SUMMARY=false

while [[ $# -gt 0 ]]; do
  case "$1" in
    debug|release) KIND="$1"; shift ;;
    --sdk-root) SDK_ROOT="$2"; shift 2 ;;
    --summary) SUMMARY=true; shift ;;
    *) echo "Usage: $0 <debug|release> [--sdk-root <path>] [--summary]" >&2; exit 1 ;;
  esac
done
[[ -n "$KIND" ]] || { echo "debug or release?" >&2; exit 1; }
[[ -f "$SDK_ROOT/include/plugin_interface.h" ]] || { echo "SDK not found: $SDK_ROOT (clone https://github.com/AlienXAXS/StarRupture-Plugin-SDK.git here with --recurse-submodules)" >&2; exit 1; }
[[ -d "$SDK_ROOT/StarRupture SDK/Server/SDK" ]] || { echo "Game SDK missing: run: git -C $SDK_ROOT submodule update --init --recursive" >&2; exit 1; }

MSBUILD=""
VSWHERE="/mnt/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
if [[ -x "$VSWHERE" ]]; then
  W="$("$VSWHERE" -latest -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | tr -d '\r' | head -n 1)"
  [[ -n "$W" ]] && MSBUILD="$(wslpath -u "$W")"
fi
[[ -n "$MSBUILD" ]] || { echo "MSBuild.exe not found (install Visual Studio 2022 / Build Tools, v143 toolset)" >&2; exit 1; }

CONFIG="Server $(tr 'a-z' 'A-Z' <<<"${KIND:0:1}")${KIND:1}"
LOG="$DIR/build_server.log"
: > "$LOG"
set +e
"$MSBUILD" "$(wslpath -w "$DIR/MorePlayer_Plugin.sln")" /t:MorePlayer_Plugin /m \
  /p:Configuration="$CONFIG" /p:Platform=x64 \
  /p:SolutionDir="$(wslpath -w "$DIR")\\" \
  /p:PluginSdkRootDir="$(wslpath -w "$SDK_ROOT")\\" \
  /fileLogger "/fileLoggerParameters:LogFile=$(wslpath -w "$LOG");Verbosity=normal" >/dev/null 2>&1
STATUS=$?
set -e
if $SUMMARY || [[ $STATUS -ne 0 ]]; then
  grep -aE "error C[0-9]+|fatal error|: error |^[[:space:]]*[0-9]+ (Warning|Error)\(s\)" "$LOG" | sort -u | head -30 || true
fi
echo "Build $CONFIG: $([[ $STATUS -eq 0 ]] && echo OK || echo FAILED) (log: $LOG)"
[[ $STATUS -eq 0 ]] && echo "DLL: $DIR/build/$CONFIG/Plugins/MorePlayer_Plugin.dll"
exit $STATUS
