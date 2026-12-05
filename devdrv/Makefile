CXX ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Wpedantic -Iinclude
CORE := src/classify.cpp src/suggest.cpp src/report.cpp src/demo.cpp src/console.cpp src/catalog.cpp

.PHONY: all test demo clean

all: build/devdrv build/devdrv_tests

build/devdrv: src/main.cpp src/scan_stub.cpp $(CORE)
	mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ src/main.cpp src/scan_stub.cpp $(CORE)

build/devdrv_tests: tests/logic_test.cpp $(CORE)
	mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ tests/logic_test.cpp $(CORE)

test: build/devdrv_tests
	./build/devdrv_tests

demo: build/devdrv
	./build/devdrv --demo

clean:
	rm -rf build
