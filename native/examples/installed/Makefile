# SPDX-License-Identifier: Apache-2.0
#
# The examples built with make against an installed SDK (Linux, macOS):
#
#   make -C <sdk>/share/depz/examples OUT=$PWD/build
#   LD_LIBRARY_PATH=<sdk>/lib ./build/list_cameras        # macOS: DYLD_LIBRARY_PATH
#
# (or link with -Wl,-rpath,<sdk>/lib, as the quick start shows). Run from this folder
# (make -C). In the installed SDK the flags are the SDK's own folders, named from here
# (DEPZ_SDK = ../../..: relative, so a space or a non-ASCII letter in the SDK's path does no
# harm). DEPZ_SDK= (empty), or the sources' copy of this file: pkg-config's flags instead
# (PKG_CONFIG_PATH=<sdk>/lib/pkgconfig), which older pkg-config versions break for a path
# with a space or a non-ASCII letter (0.29: Ubuntu 22.04, JetPack 6).
PKG_CONFIG ?= pkg-config
CC ?= cc
CXX ?= c++
OUT ?= build
# The sources: here when installed, one folder up in the SDK's source tree.
SRC := $(if $(wildcard list_cameras.c),.,..)
# The installed SDK this folder is part of (share/depz/examples), when it is one.
DEPZ_SDK ?= $(if $(wildcard ../../../include/depz/depz.h),../../..)
SDK_LIB := $(if $(DEPZ_SDK),$(firstword $(foreach d,lib lib64,$(if $(wildcard $(DEPZ_SDK)/$(d)/libdepz.*),$(DEPZ_SDK)/$(d)))))

ifneq ($(DEPZ_SDK),)
BASE := -I"$(DEPZ_SDK)/include" -L"$(SDK_LIB)" -ldepz
DEPTH := -I"$(DEPZ_SDK)/include" -L"$(SDK_LIB)" -ldepz_depth -ldepz_inference -ldepz
FOUND := $(SDK_LIB)
MISSING := no libdepz under $(DEPZ_SDK)/lib or $(DEPZ_SDK)/lib64
else
BASE := $(shell $(PKG_CONFIG) --cflags --libs depz)
DEPTH := $(shell $(PKG_CONFIG) --cflags --libs depz-depth)
FOUND := $(and $(BASE),$(DEPTH))
MISSING := pkg-config finds no depz: set PKG_CONFIG_PATH=<sdk>/lib/pkgconfig
endif

all:
	@test -n "$(FOUND)" || { echo "$(MISSING)"; exit 1; }
	mkdir -p "$(OUT)"
	$(CC) -std=c99 -O2 "$(SRC)/list_cameras.c" -o "$(OUT)/list_cameras" $(BASE)
	$(CXX) -std=c++17 -O2 "$(SRC)/list_cameras.cpp" -o "$(OUT)/list_cameras_cpp" $(BASE)
	$(CC) -std=c99 -O2 "$(SRC)/depth_to_disk.c" -o "$(OUT)/depth_to_disk" $(DEPTH)
	$(CXX) -std=c++17 -O2 "$(SRC)/depth_to_disk.cpp" -o "$(OUT)/depth_to_disk_cpp" $(DEPTH)
	$(CC) -std=c99 -O2 -I"$(SRC)" "$(SRC)/custom_stage.c" -o "$(OUT)/custom_stage_c" $(BASE)
	$(CXX) -std=c++17 -O2 -I"$(SRC)" "$(SRC)/custom_stage.cpp" -o "$(OUT)/custom_stage" $(BASE)

.PHONY: all
