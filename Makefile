.PHONY: all build clean mrproper dist distclean print-version print-title-id

GIT_TAG := $(shell git describe --tags `git rev-list --tags --max-count=1`)
GIT_TAG_COMMIT_COUNT := +$(shell git rev-list  `git rev-list --tags --no-walk --max-count=1`..HEAD --count)
ifeq ($(GIT_TAG_COMMIT_COUNT),+0)
	GIT_TAG_COMMIT_COUNT := 
endif

# The sysmodule's Atmosphere title ID. Also hardcoded, unavoidably, in one file the
# toolchain reads directly: src/app/sys-con.json (the NPDM config, three times).
# Change both together. Everything else derives it from here -- including tools/devtools,
# via the print-title-id target below.
TITLE_ID			:= 690000000000000D

SOURCE_DIR			:= src
OUT_DIR				:= out
OUT_ZIP				:= sys-con-$(GIT_TAG)$(GIT_TAG_COMMIT_COUNT).zip

all: build
	rm -rf $(OUT_DIR)
	mkdir -p $(OUT_DIR)/atmosphere/contents/$(TITLE_ID)/flags
	mkdir -p $(OUT_DIR)/config/sys-con
	mkdir -p $(OUT_DIR)/switch/.packages/sys-con
	touch $(OUT_DIR)/atmosphere/contents/$(TITLE_ID)/flags/boot2.flag
	cp $(SOURCE_DIR)/app/build/sys-con.nsp $(OUT_DIR)/atmosphere/contents/$(TITLE_ID)/exefs.nsp
	cp $(SOURCE_DIR)/companion/build/sys-con.nro $(OUT_DIR)/switch/sys-con.nro
	cp $(SOURCE_DIR)/app/toolbox.json $(OUT_DIR)/atmosphere/contents/$(TITLE_ID)/toolbox.json
	cp $(SOURCE_DIR)/app/config.ini $(OUT_DIR)/config/sys-con/config.ini
	cp $(SOURCE_DIR)/ultrahand/package.ini $(OUT_DIR)/switch/.packages/sys-con/package.ini
	@echo [DONE] sys-con compiled successfully. All files have been placed in $(OUT_DIR)/

build:
	$(MAKE) -C $(SOURCE_DIR)

# Single source of truth for the release version string. The CI workflow reads this rather
# than reimplementing the `git describe` logic above, which it used to duplicate verbatim.
print-version:
	@echo $(GIT_TAG)$(GIT_TAG_COMMIT_COUNT)

# Single source of truth for the title ID, read by tools/devtools so the console-side
# paths it builds cannot drift from what `make all` actually lays out.
print-title-id:
	@echo $(TITLE_ID)

clean:
	$(MAKE) -C $(SOURCE_DIR) clean
	rm -rf $(OUT_DIR)
	rm -f $(OUT_ZIP)
	
mrproper: clean
	$(MAKE) -C $(SOURCE_DIR) mrproper

dist: clean all
	cd $(OUT_DIR)/ && zip -r ../$(OUT_ZIP) .
	
distclean: mrproper all
	cd $(OUT_DIR)/ && zip -r ../$(OUT_ZIP) .
