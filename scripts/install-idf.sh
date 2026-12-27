#!/bin/sh
# Install the pinned ESP-IDF and its esp32s3 tools outside this repo (default ~/.local/share/esp-idf).
# Idempotent: a second run only checks the checkout. The clone is verified against the pinned commit;
# idf_tools.py checks the SHA-256 of every tool archive it downloads against its tools.json.
# Usage: scripts/install-idf.sh IDF_HOME VERSION COMMIT
set -eu
home=$1 version=$2 commit=$3
idf=$home/esp-idf-$version
export IDF_TOOLS_PATH=$home/tools

if [ ! -d "$idf/.git" ]; then
  mkdir -p "$home"
  git clone --quiet --branch "$version" --depth 1 --recursive --shallow-submodules --jobs 8 \
    https://github.com/espressif/esp-idf.git "$idf.tmp"
  mv "$idf.tmp" "$idf"
fi
head=$(git -C "$idf" rev-parse HEAD)
[ "$head" = "$commit" ] || { echo "ESP-IDF $version is at $head, expected $commit" >&2; exit 1; }

# ESP-IDF 5.4's Python requirements have no wheels for very new Pythons: build its venv on 3.12 from uv.
py=$(uv python find 3.12 2>/dev/null || { uv python install 3.12 >&2 && uv python find 3.12; })
bin=$home/python-bin
mkdir -p "$bin"
# A wrapper, not a symlink: venv resolves its base interpreter from the path it was started by.
rm -f "$bin/python3"
printf '#!/bin/sh\nexec "%s" "$@"\n' "$py" > "$bin/python3"
chmod +x "$bin/python3"
PATH=$bin:$PATH "$idf/install.sh" esp32s3
PATH=$bin:$PATH python3 "$idf/tools/idf_tools.py" install cmake ninja
echo "ESP-IDF $version ($commit) ready in $idf"
