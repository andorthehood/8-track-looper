TARGET = eight_track_looper
CPP_SOURCES = src/main.cpp src/engine.cpp src/led_profile.cpp
LIBDAISY_DIR ?= libs/libDaisy
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core

# Use BENCHMARK=1 only for the documented on-device stress test.
BENCHMARK ?= 0
ifneq ($(BENCHMARK),0)
ifneq ($(BENCHMARK),1)
$(error BENCHMARK must be 0 or 1)
endif
endif
C_DEFS += -DLOOPER_BENCHMARK=$(BENCHMARK)

include $(SYSTEM_FILES_DIR)/Makefile

# Changing the stress-test option must never leave a stale main.o in the image.
.PHONY: FORCE
build/benchmark-mode: FORCE | build
	@echo $(BENCHMARK) > $@.tmp
	@if ! cmp -s $@.tmp $@; then mv $@.tmp $@; else rm $@.tmp; fi
build/main.o: build/benchmark-mode

.PHONY: build_libs test test-sanitize flash
build_libs:
	$(MAKE) -C $(LIBDAISY_DIR)

test:
	$(MAKE) -C tests

test-sanitize:
	$(MAKE) -C tests SANITIZE=1

# Explicitly build before flashing; libDaisy's raw program-dfu target does not.
flash: all
	$(MAKE) program-dfu
