ESPTOOL  := uvx esptool@5.7.0
PORT     ?= $(shell scripts/port.sh)
STAMP    := $(shell date +%Y%m%d-%H%M%S)

# ESP-IDF, pinned to a release tag and the commit it points at; installed outside the repo by `make idf`.
IDF_VERSION := v5.4.5
IDF_COMMIT  := 5e2c8faca4791cfcd64457a26109ab64b2c7dfc4
IDF_HOME    ?= $(HOME)/.local/share/esp-idf
IDF_PATH    := $(IDF_HOME)/esp-idf-$(IDF_VERSION)
IDF         := scripts/idf.sh $(IDF_HOME) $(IDF_VERSION)
# ON_BATTERY=1 sleeps as on battery while on USB, to follow the sleep path in the logs.
# SPIKE=1 builds the hardware spike console (firmware/main/spike.cpp) instead of the apps.
BUILD       := build/$(if $(SPIKE),spike,firmware)
GEN         := $(BUILD)/gen
IDF_ARGS    := -C firmware -B $(CURDIR)/$(BUILD) -DSDKCONFIG=$(CURDIR)/$(BUILD)/sdkconfig -DSTICKY_SPIKE=$(if $(SPIKE),1,0) \
               -DSTICKY_ON_BATTERY=$(if $(ON_BATTERY),1,0)
# The drawing service. Point it at a test instance with e.g. `make flash DRAWINGS_URL=http://192.168.1.20:8787`.
DRAWINGS_URL ?= https://sticky.home.timvink.nl

# The ESPHome firmware, until the ESP-IDF firmware replaces it: make esphome-flash, esphome-ota, esphome-logs.
ESPHOME  := scripts/with-secrets.sh uvx esphome@2026.12.2
CONFIG   := firmware/pokemon-temp.yaml

OFFICIAL_URL    := https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky/releases/download/firmware-official-v1.2.0/reterminal_sticky_1_2_0.bin
OFFICIAL_BIN    := backups/official/reterminal_sticky_1_2_0.bin
OFFICIAL_SHA256 := 5cd55031ddee26cf32ed9e01dd89ed8d820bdbfe752d0140b136177fab26a2a2

.PHONY: port info backup idf test preview build _build flash logs clean restore restore-official esphome-flash esphome-ota esphome-logs
.DEFAULT_GOAL := build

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

# The screens as the firmware draws them, rendered on the Mac into build/preview/*.bmp (grey and dithered).
preview: test
	uv run --quiet --script firmware/gen/assets.py assets $(GEN) build/cache
	mkdir -p build/preview
	c++ $(TEST_FLAGS) -Ifirmware/test/preview -Ifirmware/main -I$(GEN) -DASSETS_BIN='"$(CURDIR)/$(GEN)/assets.bin"' \
		firmware/test/preview/preview.cpp firmware/test/preview/blob.S firmware/main/ui.cpp firmware/main/assets_lookup.cpp \
		$(GEN)/assets.cpp firmware/components/logic/*.cpp build/test/cJSON.o -o build/preview/run
	build/preview/run build/preview

# The firmware. Secrets exist only while scripts/with-secrets.sh runs; the generated headers go into $(GEN).
build:
	scripts/with-secrets.sh $(MAKE) --no-print-directory _build

_build:
	@# sdkconfig is generated from sdkconfig.defaults; regenerate it when the defaults change.
	@test ! -f $(BUILD)/sdkconfig -o $(BUILD)/sdkconfig -nt firmware/sdkconfig.defaults || rm $(BUILD)/sdkconfig
	python3 firmware/gen/settings.py firmware/secrets.yaml $(GEN) $(DRAWINGS_URL)
	uv run --quiet --script firmware/gen/assets.py assets $(GEN) build/cache
	$(IDF) idf.py $(IDF_ARGS) build

flash: port build
	$(IDF) idf.py $(IDF_ARGS) -p $(PORT) -b 460800 flash

# UART0 through the CH343P at 115200. Opening the port resets the Sticky (auto-reset circuit). Quit with Ctrl+].
logs: port
	$(IDF) idf.py $(IDF_ARGS) -p $(PORT) monitor

esphome-flash: port
	$(ESPHOME) run $(CONFIG) --device $(PORT)

esphome-ota:
	$(ESPHOME) run $(CONFIG) --device sticky.local

esphome-logs: port
	$(ESPHOME) logs $(CONFIG) --device $(PORT)

# The build output embeds the Wi-Fi passwords and the drawings token; this removes it.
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
