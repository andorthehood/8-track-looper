TARGET = eight_track_looper
CPP_SOURCES = src/main.cpp src/engine.cpp src/led_profile.cpp src/field_ui.cpp \
	src/diagnostics.cpp src/benchmark_workload.cpp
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

# Relink after rebuilding the SDK, even when application sources are unchanged.
$(BUILD_DIR)/$(TARGET).elf: $(LIBDAISY_DIR)/build/libdaisy.a

# OpenOCD must program the image for the currently requested benchmark mode.
.PHONY: program
program: all

# Record the mode only after every firmware artifact has built successfully.
# Failed mode switches must remain mismatched so the next attempt retries them.
.PHONY: all FORCE
all:
	@echo $(BENCHMARK) > build/benchmark-mode.tmp
	@if ! cmp -s build/benchmark-mode.tmp build/benchmark-mode; then mv build/benchmark-mode.tmp build/benchmark-mode; else rm build/benchmark-mode.tmp; fi

# GNU Make 3.81 compares one-second timestamps. Compare the last successful mode
# while parsing and force the entire changed chain, even within the same second.
ifneq ($(shell cat build/benchmark-mode 2>/dev/null),$(BENCHMARK))
build/main.o build/diagnostics.o build/$(TARGET).elf build/$(TARGET).hex build/$(TARGET).bin: FORCE
endif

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
