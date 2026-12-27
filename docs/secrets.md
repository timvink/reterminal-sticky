# Secrets

The firmware needs the passwords of the Wi-Fi networks `Meterkast` and `VinkMesh` and the drawing service's token. They live in the rbw vault, in the entry `file-backup:reterminal-sticky/firmware/secrets.yaml`. Its format is [firmware/secrets.example.yaml](../firmware/secrets.example.yaml).

`make build` and `make flash` run the build through [scripts/with-secrets.sh](../scripts/with-secrets.sh). The script:

1. checks the vault is unlocked (`rbw unlock` if not)
2. restores `firmware/secrets.yaml` from the vault
3. runs the build, where [firmware/gen/settings.py](../firmware/gen/settings.py) writes `build/firmware/gen/secrets.h` (never into the source tree)
4. deletes `firmware/secrets.yaml` again, even if the build fails, and makes `build/` readable only by you

## Changing a secret

```sh
H=~/.local/share/chezmoi/agents/skills/vault/file-vault-sync.sh
$H restore firmware/secrets.yaml
$EDITOR firmware/secrets.yaml
$H update firmware/secrets.yaml && rm firmware/secrets.yaml
make flash
```

## Where the secrets still end up

The firmware must contain them, so they are in plain text:

- **In the build output** under `build/`: the generated `secrets.h`, the `.elf` and `.bin` images. `make clean` deletes it.
- **On the device's flash.** Flash encryption is off, so anyone with the Sticky and a USB cable can read them out.
- **In a `make backup` dump** taken after flashing this firmware.
