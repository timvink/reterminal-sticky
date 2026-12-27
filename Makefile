ESPTOOL  := uvx esptool@5.7.0
PORT     ?= $(firstword $(wildcard /dev/cu.wchusbserial* /dev/cu.usbmodem* /dev/cu.usbserial*))
STAMP    := $(shell date +%Y%m%d-%H%M%S)

# ESP-IDF, pinned to a release tag and the commit it points at; installed outside the repo by `make idf`.
IDF_VERSION := v5.4.5
IDF_COMMIT  := 5e2c8faca4791cfcd64457a26109ab64b2c7dfc4
IDF_HOME    ?= $(HOME)/.local/share/esp-idf
IDF_PATH    := $(IDF_HOME)/esp-idf-$(IDF_VERSION)
IDF         := scripts/idf.sh $(IDF_HOME) $(IDF_VERSION)
BUILD       := build/firmware
# The drawing service. Point it at a test instance with e.g. `make flash DRAWINGS_URL=http://192.168.1.20:8787`.
DRAWINGS_URL ?= https://sticky.home.timvink.nl

# The ESPHome firmware, until the ESP-IDF firmware replaces it.
ESPHOME  := scripts/with-secrets.sh uvx esphome@2026.12.2
CONFIG   := firmware/pokemon-temp.yaml

OFFICIAL_URL    := https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky/releases/download/firmware-official-v1.2.0/reterminal_sticky_1_2_0.bin
OFFICIAL_BIN    := backups/official/reterminal_sticky_1_2_0.bin
OFFICIAL_SHA256 := 5cd55031ddee26cf32ed9e01dd89ed8d820bdbfe752d0140b136177fab26a2a2

.PHONY: port info backup idf test compile ota clean restore restore-official
.DEFAULT_GOAL := test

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

idf:
	scripts/install-idf.sh $(IDF_HOME) $(IDF_VERSION) $(IDF_COMMIT)

# Unit tests of the pure logic (firmware/components/logic), built for and run on this Mac.
TEST_FLAGS := -std=c++17 -g -O1 -fsanitize=address,undefined -Ifirmware/components/logic -I$(IDF_PATH)/components/json/cJSON
test:
	@test -f $(IDF_PATH)/components/json/cJSON/cJSON.c || { echo "cJSON comes with ESP-IDF: run 'make idf'"; exit 1; }
	mkdir -p build/test
	cc -g -O1 -fsanitize=address,undefined -Wno-deprecated-declarations -c $(IDF_PATH)/components/json/cJSON/cJSON.c -o build/test/cJSON.o
	c++ $(TEST_FLAGS) -Wall -Wextra -Werror firmware/components/logic/*.cpp firmware/test/*.cpp build/test/cJSON.o -o build/test/run
	build/test/run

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
	rm -rf firmware/.esphome build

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
