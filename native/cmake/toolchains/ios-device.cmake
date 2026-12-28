# SPDX-License-Identifier: Apache-2.0
#
# iOS and iPadOS, arm64: iPhone and iPad themselves (a toolchain file, so that OpenCV's own build gets the same:
# cmake/OpenCV.cmake; packages/depz-camera-sdk-swift/tools/build_native_ios.sh uses both).
set(CMAKE_SYSTEM_NAME iOS)
set(CMAKE_SYSTEM_PROCESSOR arm64)
set(CMAKE_OSX_SYSROOT iphoneos)
set(CMAKE_OSX_ARCHITECTURES arm64)
set(CMAKE_OSX_DEPLOYMENT_TARGET 17.0)
set(CMAKE_MACOSX_BUNDLE OFF)
# packages of ours are outside the SDK's root (the minimal OpenCV)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
