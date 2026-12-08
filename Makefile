BUILD_DIR ?= build/Release
JOBS ?= 4
CMAKE_ARGS ?=

.PHONY: all configure run

all: configure
	cmake --build "$(BUILD_DIR)" --config Release --target ds2parser --parallel $(JOBS)

configure:
	cmake -S . -B "$(BUILD_DIR)" -DCMAKE_BUILD_TYPE=Release $(CMAKE_ARGS)

run: all
	./$(BUILD_DIR)/ds2parser