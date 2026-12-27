#!/bin/sh
# Run a command in the pinned ESP-IDF environment that scripts/install-idf.sh installed.
# Usage: scripts/idf.sh IDF_HOME VERSION idf.py ...
set -eu
home=$1 version=$2
shift 2
export IDF_PATH=$home/esp-idf-$version
export IDF_TOOLS_PATH=$home/tools
[ -f "$IDF_PATH/export.sh" ] || { echo "ESP-IDF $version is not installed: run 'make idf'" >&2; exit 1; }
# The Python env was built on 3.12 (see install-idf.sh); export.sh picks the env by the python3 on PATH.
PATH=$home/python-bin:$PATH
. "$IDF_PATH/export.sh" >/dev/null 2>&1 || { echo "ESP-IDF export failed: rerun make idf" >&2; exit 1; }
exec "$@"
