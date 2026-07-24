.DEFAULT_GOAL := help

PIO ?= pio
PIO_ENV ?= firebeetle2_esp32c6
PYTHON ?= python3
PORT ?=
RELEASE_TOOL := tools/release-build/build_release.py
WEB_TOOL := tools/web-build/build_web.py
BUILD_COMPONENTS := release web demo esp all
VERIFY_COMPONENTS := release web demo esp all
CLEAN_COMPONENTS := all release web demo esp

.PHONY: help build verify clean test test-web deploy flash

validate-component = $(if $(filter $(1),$(2)),,$(error Invalid COMPONENT '$(1)'; choose one of: $(2)))

help:
	@printf '%s\n' \
		'make build [COMPONENT=...]  Build release (default), web, demo, esp, or all.' \
		'make verify [COMPONENT=...] Verify release (default), web, demo, esp, or all.' \
		'make clean [COMPONENT=...]  Clean all (default), release, web, demo, or esp.' \
		'make test                   Build the release and run native/browser tests.' \
		'make test-web               Run source frontend tests in headless Chrome/Edge.' \
		'make deploy PORT=<port>     Clean, build, verify, and flash web plus ESP32 images.' \
		'make flash PORT=<port>      Flash verified files already under build/esp-image.' \
		'' \
		'Components: release=web+esp, web, demo, esp, all=release+demo' \
		'Optional variables: COMPONENT=<name> PIO=<command> PYTHON=<command> PIO_ENV=<environment>'

build: COMPONENT ?= release
build:
	$(call validate-component,$(COMPONENT),$(BUILD_COMPONENTS))
	$(if $(filter release all,$(COMPONENT)),$(PYTHON) $(WEB_TOOL) build --target web)
	$(if $(filter web,$(COMPONENT)),$(PYTHON) $(WEB_TOOL) build --target web)
	$(if $(filter esp,$(COMPONENT)),$(PYTHON) $(WEB_TOOL) verify --target web)
	$(if $(filter release esp all,$(COMPONENT)),$(PYTHON) $(RELEASE_TOOL) build --pio "$(PIO)" --environment "$(PIO_ENV)")
	$(if $(filter demo all,$(COMPONENT)),$(PYTHON) $(WEB_TOOL) build --target demo)

verify: COMPONENT ?= release
verify:
	$(call validate-component,$(COMPONENT),$(VERIFY_COMPONENTS))
	$(if $(filter release web all,$(COMPONENT)),$(PYTHON) $(WEB_TOOL) verify --target web)
	$(if $(filter release esp all,$(COMPONENT)),$(PYTHON) $(RELEASE_TOOL) verify)
	$(if $(filter demo all,$(COMPONENT)),$(PYTHON) $(WEB_TOOL) verify --target demo)

clean: COMPONENT ?= all
clean:
	$(call validate-component,$(COMPONENT),$(CLEAN_COMPONENTS))
	$(if $(filter all release web,$(COMPONENT)),$(PYTHON) $(WEB_TOOL) clean --target web)
	$(if $(filter all release esp,$(COMPONENT)),$(PYTHON) $(RELEASE_TOOL) clean)
	$(if $(filter all demo,$(COMPONENT)),$(PYTHON) $(WEB_TOOL) clean --target demo)

test:
	+@$(MAKE) --no-print-directory build COMPONENT=release
	+@$(MAKE) --no-print-directory test-web
	PIO_ENV="$(PIO_ENV)" bash tools/native-test/test_native.sh

test-web:
	$(PYTHON) tools/web-test/run.py

deploy:
	@if [ -z "$(strip $(PORT))" ]; then \
		echo 'PORT is required. Confirm the current port, then run: make deploy PORT=<port>' >&2; \
		exit 2; \
	fi
	$(MAKE) clean COMPONENT=release
	$(MAKE) build COMPONENT=release
	$(MAKE) flash PORT="$(PORT)"

flash:
	@if [ -z "$(strip $(PORT))" ]; then \
		echo 'PORT is required. Confirm the current port, then run: make flash PORT=<port>' >&2; \
		exit 2; \
	fi
	$(MAKE) verify COMPONENT=release
	$(PYTHON) $(RELEASE_TOOL) flash --pio "$(PIO)" --port "$(PORT)"
