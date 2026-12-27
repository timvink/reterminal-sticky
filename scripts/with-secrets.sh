#!/bin/sh
# Run a command with firmware/secrets.yaml restored from the rbw vault, and delete it afterwards.
# The vault entry is file-backup:reterminal-sticky/firmware/secrets.yaml (see docs/secrets.md).
set -eu

cd "$(dirname "$0")/.."
secrets=firmware/secrets.yaml
helper=${VAULT_FILE_SYNC:-$HOME/.local/share/chezmoi/agents/skills/vault/file-vault-sync.sh}

if [ -e "$secrets" ]; then
  echo "$secrets already exists. Back it up with '$helper update $secrets', then delete it." >&2
  exit 1
fi
rbw unlocked 2>/dev/null || { echo "The vault is locked: run 'rbw unlock' first." >&2; exit 2; }

# ESPHome's build output (generated main.cpp, firmware images) embeds the secrets: keep it private to this user.
trap 'rm -f "$secrets"; chmod -R go-rwx firmware/.esphome 2>/dev/null || true' EXIT INT TERM
"$helper" restore "$secrets" >/dev/null
"$@"
