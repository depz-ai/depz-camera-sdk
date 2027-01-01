# SPDX-License-Identifier: Apache-2.0
#
# cmake -DBUILD=<OpenCV's build folder> -P opencv_neutral_paths.cmake, after its configure: two generated
# files name folders of the machine that builds, and both end up in the library. The build information keeps
# the programs' names (compiler, ninja, Python) without their folders and loses the path maps themselves;
# OPENCV_BUILD_DIR (cv::utils::findDataFile, unused by the SDK) is a word.
file(READ "${BUILD}/modules/core/version_string.inc" text)
string(REGEX REPLACE "(-ffile-prefix-map=|/d1trimfile:)[^ \"]*" "" text "${text}")
string(REGEX REPLACE "([ \"])[A-Za-z]:/[^\"\\\\]*/" "\\1" text "${text}")
string(REGEX REPLACE "([ \"])/[^ \"\\\\]*/" "\\1" text "${text}")
file(WRITE "${BUILD}/modules/core/version_string.inc" "${text}")
file(READ "${BUILD}/opencv_data_config.hpp" text)
string(REGEX REPLACE "#define OPENCV_BUILD_DIR [^\n]*" "#define OPENCV_BUILD_DIR \"opencv-build\"" text "${text}")
file(WRITE "${BUILD}/opencv_data_config.hpp" "${text}")
