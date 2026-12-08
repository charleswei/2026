CXX ?= g++
MINGW_CXX ?= x86_64-w64-mingw32-g++
WINDRES ?= x86_64-w64-mingw32-windres

SRC = src/main.cpp src/smbios.cpp src/present.cpp
OUT = dist/meminfo-gui.exe

.PHONY: all test clean

all: $(OUT)

res/meminfo.ico: tools/make_icon.py
	python3 tools/make_icon.py res/meminfo.ico

build/meminfo.res: res/meminfo.rc res/meminfo.manifest res/meminfo.ico
	mkdir -p build
	$(WINDRES) -O coff -i res/meminfo.rc -o build/meminfo.res

$(OUT): $(SRC) src/smbios.h src/present.h build/meminfo.res
	mkdir -p dist
	$(MINGW_CXX) -std=c++17 -O2 -Wall -Wextra -Werror -municode -mwindows \
		-DUNICODE -D_UNICODE -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 \
		-finput-charset=UTF-8 -Isrc $(SRC) build/meminfo.res -o $(OUT) \
		-s -static -static-libgcc -static-libstdc++ \
		-lcomctl32 -luxtheme -lgdi32 -luser32 -lkernel32

build/test_smbios: tests/test_smbios.cpp src/smbios.cpp src/present.cpp src/smbios.h src/present.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -Werror -Isrc tests/test_smbios.cpp src/smbios.cpp src/present.cpp -o build/test_smbios

test: build/test_smbios
	./build/test_smbios

clean:
	rm -rf build dist
