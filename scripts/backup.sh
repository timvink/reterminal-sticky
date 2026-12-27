#!/bin/sh
# Dump the whole 32MB flash in 512KB chunks, retrying each, because reads through the CH343 hit sporadic serial errors.
# Finished chunks are kept in OUT.parts/, so a rerun with the same OUT resumes where the last one stopped.
# Usage: scripts/backup.sh PORT OUT.bin
set -eu
port=$1 out=$2
esptool=${ESPTOOL:-uvx esptool@5.7.0}
chunk=$((0x80000)) total=$((0x2000000))
parts=$out.parts
mkdir -p "$parts"

off=0
while [ "$off" -lt "$total" ]; do
  part=$(printf '%s/%08x.bin' "$parts" "$off")
  [ -f "$part" ] && [ "$(wc -c < "$part")" -eq "$chunk" ] && { off=$((off + chunk)); continue; }
  for try in 1 2 3 4 5 6 7 8 9 10; do
    if $esptool --chip esp32s3 --port "$port" --baud 460800 read-flash "$off" "$chunk" "$part" >/dev/null 2>&1 \
      && [ "$(wc -c < "$part" 2>/dev/null || echo 0)" -eq "$chunk" ]; then
      break
    fi
    rm -f "$part"
    [ "$try" -eq 10 ] && { printf 'Chunk at 0x%08x failed 10 times; rerun to resume\n' "$off" >&2; exit 1; }
    printf 'Retrying chunk at 0x%08x\n' "$off" >&2
    sleep 1
  done
  printf 'Read 0x%08x\n' "$off"
  off=$((off + chunk))
done

cat "$parts"/*.bin > "$out"
[ "$(wc -c < "$out")" -eq "$total" ]
rm -rf "$parts"
shasum -a 256 "$out" | sed "s|  .*/|  |" > "$out.sha256"
cat "$out.sha256"
