# SPDX-License-Identifier: Apache-2.0
#
# Run as OpenCV's PATCH_COMMAND (cmake -P, in its source folder): the list of picture formats that cv::imdecode
# walks through is never destroyed. OpenCV has it as a static object, which exit() destroys while the SDK's threads
# may still decode: a program whose main returned with a pipeline running crashed in 1 of 5 runs.
set(_file "${CMAKE_CURRENT_SOURCE_DIR}/modules/imgcodecs/src/loadsave.cpp")
file(READ "${_file}" _src)
set(_old "    static ImageCodecInitializer g_codecs;")
set(_new "    static ImageCodecInitializer& g_codecs = *new ImageCodecInitializer;")
string(FIND "${_src}" "${_new}" _done)
if(_done EQUAL -1)
  string(FIND "${_src}" "${_old}" _at)
  if(_at EQUAL -1)
    message(FATAL_ERROR "opencv_lasting_codecs.cmake: the list is not in ${_file}")
  endif()
  string(REPLACE "${_old}" "${_new}" _src "${_src}")
  file(WRITE "${_file}" "${_src}")
endif()
