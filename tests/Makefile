CXX ?= c++
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++14 -Wall -Wextra -Werror -pedantic -I../src -pthread
SANITIZE ?= 0

ifeq ($(SANITIZE),1)
CXXFLAGS += -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
SUFFIX = _sanitized
else
SUFFIX =
endif

BINARY = build/test_looper$(SUFFIX)
CONTROL_BINARY = build/test_controls$(SUFFIX)
WORKLOAD_BINARY = build/test_workload$(SUFFIX)
UI_BINARY = build/test_ui_schedule$(SUFFIX)
FRESH_BINARY = build/test_fresh_frames$(SUFFIX)

SOURCES = test_looper.cpp ../src/engine.cpp ../src/led_profile.cpp
HEADERS = $(wildcard ../src/*.h)

.PHONY: all test clean
all: test

test: $(BINARY) $(CONTROL_BINARY) $(WORKLOAD_BINARY) $(UI_BINARY) $(FRESH_BINARY)
	./$(BINARY)
	./$(CONTROL_BINARY)
	./$(WORKLOAD_BINARY)
	./$(UI_BINARY)
	./$(FRESH_BINARY)
	python3 -m unittest discover -s . -p 'test_*.py' -v

$(BINARY): $(SOURCES) $(HEADERS) Makefile | build
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

$(CONTROL_BINARY): test_controls.cpp ../src/engine.cpp $(HEADERS) Makefile | build
	$(CXX) $(CXXFLAGS) test_controls.cpp ../src/engine.cpp -o $@

$(WORKLOAD_BINARY): test_workload.cpp ../src/benchmark_workload.cpp $(HEADERS) Makefile | build
	$(CXX) $(CXXFLAGS) test_workload.cpp ../src/benchmark_workload.cpp -o $@

$(UI_BINARY): test_ui_schedule.cpp $(HEADERS) Makefile | build
	$(CXX) $(CXXFLAGS) test_ui_schedule.cpp -o $@

$(FRESH_BINARY): test_fresh_frames.cpp ../src/engine.cpp $(HEADERS) Makefile | build
	$(CXX) $(CXXFLAGS) test_fresh_frames.cpp ../src/engine.cpp -o $@

build:
	mkdir -p $@

clean:
	rm -rf build
