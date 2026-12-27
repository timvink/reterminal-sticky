ESPHOME  := scripts/with-secrets.sh uvx esphome@2026.12.2
ESPTOOL  := uvx esptool@5.7.0
CONFIG   := firmware/pokemon-temp.yaml
PORT     ?= $(firstword $(wildcard /dev/cu.wchusbserial* /dev/cu.usbmodem* /dev/cu.usbserial*))
STAMP    := $(shell date +%Y%m%d-%H%M%S)

OFFICIAL_URL    := https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky/releases/download/firmware-official-v1.2.0/reterminal_sticky_1_2_0.bin
OFFICIAL_BIN    := backups/official/reterminal_sticky_1_2_0.bin
OFFICIAL_SHA256 := 5cd55031ddee26cf32ed9e01dd89ed8d820bdbfe752d0140b136177fab26a2a2

.PHONY: port info backup compile flash ota logs clean restore restore-official
.DEFAULT_GOAL := compile

port:
	@test -n "$(PORT)" || { echo "No Sticky serial port found: see docs/connecting.md"; exit 1; }
	@echo "Using $(PORT)"

info: port
	$(ESPTOOL) --port $(PORT) flash-id
	$(ESPTOOL) --port $(PORT) get-security-info

# Full 32MB dump of the factory flash. Do this once, before the first `make flash`.
# Resumable: rerun with the same OUT (make backup OUT=backups/sticky-....bin) after a failure.
OUT ?= backups/sticky-$(STAMP).bin
backup: port
	mkdir -p backups
	ESPTOOL="$(ESPTOOL)" scripts/backup.sh $(PORT) $(OUT)

compile:
	$(ESPHOME) compile $(CONFIG)

flash: port
	$(ESPHOME) run $(CONFIG) --device $(PORT)

ota:
	$(ESPHOME) run $(CONFIG) --device sticky.local

# Over USB. Without USB, http://sticky.local shows the logs.
logs: port
	$(ESPHOME) logs $(CONFIG) --device $(PORT)

# The build output embeds the Wi-Fi passwords; this removes it (the next build is a full rebuild).
clean:
	rm -rf firmware/.esphome

# Write back your own dump: make restore BACKUP=backups/sticky-YYYYMMDD-HHMMSS.bin
restore: port
	@test -f "$(BACKUP)" || { echo "Usage: make restore BACKUP=backups/sticky-....bin"; exit 1; }
	cd $(dir $(BACKUP)) && shasum -a 256 -c $(notdir $(BACKUP)).sha256
	$(ESPTOOL) --chip esp32s3 --port $(PORT) --baud 921600 write-flash 0x0 $(BACKUP)

$(OFFICIAL_BIN):
	mkdir -p $(dir $@)
	curl -fsSL -o $@.tmp $(OFFICIAL_URL)
	echo "$(OFFICIAL_SHA256)  $@.tmp" | shasum -a 256 -c
	mv $@.tmp $@

# Seeed's official firmware v1.2.0, SHA-256 verified.
restore-official: port $(OFFICIAL_BIN)
	$(ESPTOOL) --chip esp32s3 --port $(PORT) erase-flash
	$(ESPTOOL) --chip esp32s3 --port $(PORT) --baud 460800 write-flash --flash-mode dio --flash-size 32MB --flash-freq 80m 0x0 $(OFFICIAL_BIN)
