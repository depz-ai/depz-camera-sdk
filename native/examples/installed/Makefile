# SPDX-License-Identifier: Apache-2.0
#
# The examples built against an installed SDK through pkg-config (Linux, macOS):
#
#   export PKG_CONFIG_PATH=<sdk>/lib/pkgconfig
#   make -C <sdk>/share/depz/examples OUT=$PWD/build
#   LD_LIBRARY_PATH=<sdk>/lib ./build/list_cameras        # macOS: DYLD_LIBRARY_PATH
#
# (or link with -Wl,-rpath,<sdk>/lib, as the quick start shows). Run from this folder
# (make -C): paths with spaces work, which make's own targets would not allow.
PKG_CONFIG ?= pkg-config
CC ?= cc
CXX ?= c++
OUT ?= build
# The sources: here when installed, one folder up in the SDK's source tree.
SRC := $(if $(wildcard list_cameras.c),.,..)

BASE := $(shell $(PKG_CONFIG) --cflags --libs depz)
DEPTH := $(shell $(PKG_CONFIG) --cflags --libs depz-depth)

all:
	@test -n "$(BASE)" -a -n "$(DEPTH)" || { echo "pkg-config finds no depz: set PKG_CONFIG_PATH=<sdk>/lib/pkgconfig"; exit 1; }
	mkdir -p "$(OUT)"
	$(CC) -std=c99 -O2 "$(SRC)/list_cameras.c" -o "$(OUT)/list_cameras" $(BASE)
	$(CXX) -std=c++17 -O2 "$(SRC)/list_cameras.cpp" -o "$(OUT)/list_cameras_cpp" $(BASE)
	$(CC) -std=c99 -O2 "$(SRC)/depth_to_disk.c" -o "$(OUT)/depth_to_disk" $(DEPTH)
	$(CXX) -std=c++17 -O2 "$(SRC)/depth_to_disk.cpp" -o "$(OUT)/depth_to_disk_cpp" $(DEPTH)
	$(CC) -std=c99 -O2 -I"$(SRC)" "$(SRC)/custom_stage.c" -o "$(OUT)/custom_stage_c" $(BASE)
	$(CXX) -std=c++17 -O2 -I"$(SRC)" "$(SRC)/custom_stage.cpp" -o "$(OUT)/custom_stage" $(BASE)

.PHONY: all
