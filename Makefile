# EchoTrace GNU Make wrapper around CMake / CTest.
BUILD_DIR ?= build/release
BUILD_TYPE ?= Release
CMAKE_GENERATOR ?= $(shell command -v ninja >/dev/null 2>&1 && echo Ninja || echo "Unix Makefiles")

.PHONY: all cli lib test tests bench debug clean

all: cli tests

$(BUILD_DIR)/CMakeCache.txt: CMakeLists.txt cmake/ThirdParty.cmake
	cmake -S . -B $(BUILD_DIR) -G "$(CMAKE_GENERATOR)" -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) -DECHOTRACE_BUILD_TESTS=ON -DECHOTRACE_BUILD_BENCH=ON

cli: $(BUILD_DIR)/CMakeCache.txt
	cmake --build $(BUILD_DIR) --target echotrace --parallel

lib: $(BUILD_DIR)/CMakeCache.txt
	cmake --build $(BUILD_DIR) --target echotrace_lib --parallel

tests test: $(BUILD_DIR)/CMakeCache.txt
	cmake --build $(BUILD_DIR) --parallel
	ctest --test-dir $(BUILD_DIR) --output-on-failure

bench: $(BUILD_DIR)/CMakeCache.txt
	cmake --build $(BUILD_DIR) --target echotrace_bench --parallel
	./$(BUILD_DIR)/bin/echotrace_bench

debug:
	cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug -DECHOTRACE_BUILD_TESTS=ON -DECHOTRACE_BUILD_BENCH=ON
	cmake --build build/debug --parallel
	ctest --test-dir build/debug --output-on-failure

clean:
	rm -rf build
