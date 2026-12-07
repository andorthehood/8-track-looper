CXX ?= c++
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++14 -Wall -Wextra -Werror -pedantic -I../src -pthread
SANITIZE ?= 0

ifeq ($(SANITIZE),1)
CXXFLAGS += -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
BINARY = build/test_looper_sanitized
else
BINARY = build/test_looper
endif

SOURCES = test_looper.cpp ../src/engine.cpp ../src/led_profile.cpp
HEADERS = ../src/engine.h ../src/config.h ../src/led_profile.h ../src/ui_mailbox.h \
	../src/selection_key.h ../src/level_meter.h ../src/gate_recorder.h

.PHONY: all test clean
all: test

test: $(BINARY)
	./$(BINARY)

$(BINARY): $(SOURCES) $(HEADERS) Makefile | build
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

build:
	mkdir -p $@

clean:
	rm -rf build
