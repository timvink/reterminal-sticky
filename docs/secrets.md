# Secrets

The Wi-Fi passwords, the fallback access-point password and the OTA password live in the rbw vault, in the entry `file-backup:reterminal-sticky/firmware/secrets.yaml`. Its format is [firmware/secrets.example.yaml](../firmware/secrets.example.yaml).

Every ESPHome make target (`compile`, `flash`, `ota`, `logs`) runs through [scripts/with-secrets.sh](../scripts/with-secrets.sh). The script:

1. checks the vault is unlocked (`rbw unlock` if not)
2. restores `firmware/secrets.yaml` from the vault
3. runs ESPHome
4. deletes the file again, even if the build fails

## Changing a secret

```sh
H=~/.local/share/chezmoi/agents/skills/vault/file-vault-sync.sh
$H restore firmware/secrets.yaml
$EDITOR firmware/secrets.yaml
$H update firmware/secrets.yaml && rm firmware/secrets.yaml
make ota
```

## Where the secrets still end up

The firmware must contain the Wi-Fi passwords, so they are in plain text:

- **In ESPHome's build output** under `firmware/.esphome/`: the generated `main.cpp`, the `.elf` and `.bin` images, and the validated-config cache. The wrapper makes that folder readable only by you. `make clean` deletes it.
- **On the device's flash.** Flash encryption is off, so anyone with the Sticky and a USB cable can read them out.
- **In a `make backup` dump** taken after flashing this firmware.
