#!/usr/bin/env bash
# Reconfigure the PS Vita build. Set VITASDK and make sure cmake is in PATH.
if [ -z "${VITASDK:-}" ]; then
    echo "VITASDK is not set. Example: export VITASDK=/c/path/to/vitasdk" >&2
    exit 1
fi
here="$(cd "$(dirname "$0")" && pwd)"
export PATH="$VITASDK/bin:$PATH"
cd "$here/Mixtape" || exit 1
rm -rf build-vita && mkdir -p build-vita && cd build-vita || exit 1
cmake .. -G "Unix Makefiles" > cmake_config.log 2>&1
rc=$?
echo "$rc" > cmake_config.exit
tail -50 cmake_config.log
exit "$rc"
