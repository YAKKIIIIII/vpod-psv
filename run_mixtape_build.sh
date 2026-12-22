#!/usr/bin/env bash
# Build Vpod after run_mixtape_config.sh. Set VITASDK and make sure cmake is in PATH.
if [ -z "${VITASDK:-}" ]; then
    echo "VITASDK is not set. Example: export VITASDK=/c/path/to/vitasdk" >&2
    exit 1
fi
here="$(cd "$(dirname "$0")" && pwd)"
export PATH="$VITASDK/bin:$PATH"
cd "$here/Mixtape/build-vita" || exit 1
cmake --build . -j 4 > build.log 2>&1
rc=$?
echo "$rc" > build.exit
tail -35 build.log
exit "$rc"
