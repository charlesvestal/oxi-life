BUILD_DIR ?= build
BUILD_TYPE ?= MinSizeRel

all: $(BUILD_DIR)/Makefile
	cmake --build $(BUILD_DIR) --parallel

$(BUILD_DIR)/Makefile:
	cmake -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE)

test:
	sh test/run.sh

upload: all
	cmake --build $(BUILD_DIR) --target oxi_life-upload

# the release download: firmware, uploader, mirror page and notices
OXI_ONE_SDK ?= ../oxi-one-sdk
DIST := $(BUILD_DIR)/oxi-life
dist: all
	rm -rf $(DIST) $(DIST).zip
	mkdir -p $(DIST)
	cp $(BUILD_DIR)/oxi_life.syx LICENSE LICENSING.md THIRD-PARTY-LICENSES.txt $(DIST)/
	cp $(OXI_ONE_SDK)/tools/oxi_one_upload.py $(DIST)/
	cp tools/mirror/index.html $(DIST)/mirror.html
	cd $(BUILD_DIR) && zip -qrX oxi-life.zip oxi-life

# the GitHub Pages site: the install page with this firmware, and the mirror
site: all
	rm -rf $(BUILD_DIR)/site
	mkdir -p $(BUILD_DIR)/site
	cp web/index.html docs/screen.png $(BUILD_DIR)/oxi_life.syx $(BUILD_DIR)/site/
	cp tools/mirror/index.html $(BUILD_DIR)/site/mirror.html
	touch $(BUILD_DIR)/site/.nojekyll

# restart a running Oxi Life into the bootloader over USB, then upload
flash: all
	sh tools/flash.sh

clean:
	rm -rf $(BUILD_DIR)

.PHONY: all test upload dist site flash clean
