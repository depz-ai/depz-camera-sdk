# SPDX-License-Identifier: Apache-2.0
#
# The hardware gate: no ctest test reaches an attached camera without the leave
# of its variable. Resolving a camera in a build with the closed part reads its
# flash record through the camera's extension unit (requests to the camera);
# opening a stream takes the camera. So, by the text of the sources (a grep, so
# that the next test or example cannot forget it):
#   - every TEST_CASE of the tests (open and closed) that calls the scan, the
#     find (by a USB port too), the capture, the stream or the flash read either reads its gate
#     (getenv("DEPZ_TEST_CAMERA...")), or works on stand-ins only: the flash
#     read on a sysfs tree of its own and a stand-in node (sysfs_root, .open),
#     the scan or the find of stand-in cameras (setenv("DEPZ_TEST_SYSFS_ROOT"): a
#     sysfs tree of its own, nodes that do not exist; setenv("DEPZ_TEST_STAND_IN_CAMERA",
#     <file>.string()...) under setenv("DEPZ_TEST_NO_DEVICES", "1"): the library's
#     test-only stand-in camera, listed alone, no real device listed),
#     a stream or transport on /dev/null or a node that does not exist, a
#     CameraCapture built from stand_in_options(...) or from cam.options(...) of a
#     file whose stand-in opens a StandInStream (a fake CaptureStream);
#   - every control handle a test builds (V4l2Controls, open_camera_controls) is on a
#     stand-in: its io from a stand-in node (`node.io()`) or the node that does not
#     exist ("/dev/video-depz-none"), line by line, in any test source;
#   - a test of the library's block (setenv("DEPZ_TEST_NO_DEVICES", "1")) may call the
#     stream and the controls on the node that does not exist only;
#   - an example that calls the scan or the find is a ctest test of the open
#     build only: its add_test(NAME example.<stem>) sits in an if() with
#     NOT DEPZ_WITH_PRIVATE, and it is never a depz_example() (those are
#     registered in every build).
# cmake -DNATIVE=<native tree> -DPRIVATE=<closed tree> -DCONTRACTS=<contracts> -P hardware_gate.cmake
cmake_minimum_required(VERSION 3.28)

# (depz_camera_on_usb_port finds a camera as the find does. depz_usb_device_add and
# depz_camera_from_usb_fd are not calls of this list: they take a descriptor the program opened.)
# (the port's call with its "(": its name in a comment is no call)
# (depz::scan_cameras / depz::find_camera: depz.hpp's wrappers of the two)
set(CAMERA_CALLS "depz_scan_cameras|depz_find_camera|depz_camera_on_usb_port *\\(|depz::camera_on_usb_port *\\(|depz::scan_cameras|depz::find_camera|CameraCapture|read_flash_linux|V4l2Transport|V4l2Stream|open_capture_stream|open_mf_stream|open_media_source")
set(problems "")

file(GLOB tests "${NATIVE}/tests/*.cpp" "${NATIVE}/tests/*.c" "${NATIVE}/tests/parity/*.cpp"
     "${NATIVE}/tests/*.hpp" "${NATIVE}/tests/parity/*.hpp")
if(PRIVATE AND IS_DIRECTORY "${PRIVATE}/tests")
  file(GLOB private_tests "${PRIVATE}/tests/*.cpp" "${PRIVATE}/tests/*.hpp")
  list(APPEND tests ${private_tests})
endif()

foreach(f IN LISTS tests)
  file(READ "${f}" text)
  string(REPLACE ";" "," text "${text}")  # (CMake's list separator: not in the texts searched)
  if(NOT text MATCHES "${CAMERA_CALLS}")
    continue()
  endif()
  # the TEST_CASEs, each to the next
  set(rest "${text}")
  string(FIND "${rest}" "TEST_CASE(" at)
  if(at LESS 0)
    list(APPEND problems "${f}: calls a camera outside a TEST_CASE")
    continue()
  endif()
  string(SUBSTRING "${rest}" 0 ${at} head)
  if(text MATCHES "live_request\\(\\) {" AND NOT text MATCHES "live_refusal\\(c\\)")
    list(APPEND problems "${f}: live_request() does not ask live_refusal")
  endif()
  if(head MATCHES "${CAMERA_CALLS}")
    list(APPEND problems "${f}: calls a camera before its first TEST_CASE")
  endif()
  while(at GREATER_EQUAL 0)
    string(SUBSTRING "${rest}" ${at} -1 rest)
    string(SUBSTRING "${rest}" 10 -1 after)
    string(FIND "${after}" "TEST_CASE(" next)
    if(next LESS 0)
      set(chunk "${rest}")
    else()
      math(EXPR len "${next} + 10")
      string(SUBSTRING "${rest}" 0 ${len} chunk)
    endif()
    string(REGEX MATCH "TEST_CASE\\(\"[^\"]*\"" name "${chunk}")
    # a camera the environment names: through the one rule of the cameras no test may touch
    # (test_camera.hpp's no_test_may_touch, live_camera.hpp's live_refusal, unit_windows_enum.cpp's
    # live_request on it); "999:none" is no camera
    if(chunk MATCHES "getenv\\(\"DEPZ_TEST_CAMERA" AND
       NOT chunk MATCHES "no_test_may_touch\\(|live_refusal\\(|live_request\\(\\)|\"999:none\"")
      list(APPEND problems "${f}: ${name}) takes the camera the environment names without no_test_may_touch / live_refusal")
    endif()
    if(chunk MATCHES "${CAMERA_CALLS}" AND NOT chunk MATCHES "getenv\\(\"DEPZ_TEST_CAMERA")
      set(ok TRUE)
      if(chunk MATCHES "depz_scan_cameras|depz_find_camera|depz_camera_on_usb_port *\\(|depz::camera_on_usb_port *\\(|depz::scan_cameras|depz::find_camera|open_capture_stream|open_mf_stream")
        set(ok FALSE)
      endif()
      # the scan and the find on stand-in cameras only: the Linux listing on a sysfs tree
      # of the test's own (DEPZ_TEST_SYSFS_ROOT; their nodes do not exist)
      if(chunk MATCHES "setenv\\(\"DEPZ_TEST_SYSFS_ROOT\"" AND NOT chunk MATCHES "open_capture_stream|open_mf_stream")
        set(ok TRUE)
      endif()
      # the scan and the find on the library's test-only stand-in camera only
      # (DEPZ_TEST_STAND_IN_CAMERA: listed alone, real cameras never; its capture a stream of
      # its own, no node): set to a file of the test's own, under the library's block of real
      # devices (DEPZ_TEST_NO_DEVICES "1", which the stand-in passes), never a system stream opened
      if(chunk MATCHES "setenv\\(\"DEPZ_TEST_STAND_IN_CAMERA\", [a-z_]+\\.string\\(\\)"
         AND chunk MATCHES "setenv\\(\"DEPZ_TEST_NO_DEVICES\", \"1\""
         AND NOT chunk MATCHES "open_capture_stream|open_mf_stream")
        set(ok TRUE)
      endif()
      # the block itself (DEPZ_TEST_NO_DEVICES, the root conftest's for the library): the
      # opens are refused before the system call, and only on the node that does not exist
      if(chunk MATCHES "setenv\\(\"DEPZ_TEST_NO_DEVICES\", \"1\"" AND chunk MATCHES "\"/dev/video-depz-none\""
         AND NOT chunk MATCHES "\"/dev/(video[0-9]|media|v4l|bus/usb|hidraw)")
        set(ok TRUE)
      endif()
      # a CameraCapture on a stand-in stream: built from stand_in_options(...)
      # (unit_capture_stream.cpp), or from cam.options(...) of a file whose stand-in's
      # open_stream gives a StandInStream (unit_capture.cpp); never on a node
      if(chunk MATCHES "CameraCapture")
        string(REGEX MATCHALL "CameraCapture[^\n]*" uses "${chunk}")
        foreach(u IN LISTS uses)
          if(u MATCHES "\\(stand_in_options\\(" OR u MATCHES "^CameraCapture &")  # (a reference: no capture built)
          elseif(u MATCHES "^CameraCapture [a-z_]+\\(cam\\.options\\(" AND
                 text MATCHES "o\\.open_stream = \\[[^\n]*StandInStream")
          else()
            set(ok FALSE)
          endif()
        endforeach()
      endif()
      if(chunk MATCHES "read_flash_linux" AND NOT (chunk MATCHES "sysfs_root =" AND chunk MATCHES "\\.open ="))
        set(ok FALSE)
      endif()
      if(chunk MATCHES "V4l2Transport|V4l2Stream")
        string(REGEX MATCHALL "(V4l2Transport|V4l2Stream)[^\n]*" uses "${chunk}")
        foreach(u IN LISTS uses)
          if(NOT u MATCHES "\"/dev/null\"|\"/dev/video-depz-none\"|\\(fd\\)")
            set(ok FALSE)
          endif()
        endforeach()
        if(chunk MATCHES "V4l2Transport [a-z_]*\\(fd\\)" AND NOT chunk MATCHES "open\\(\"/dev/null\"")
          set(ok FALSE)
        endif()
      endif()
      if(NOT ok)
        list(APPEND problems "${f}: ${name}) reaches a camera without getenv(\"DEPZ_TEST_CAMERA...\") or stand-ins")
      endif()
    endif()
    if(next LESS 0)
      set(at -1)
    else()
      math(EXPR at "${next} + 10")
    endif()
  endwhile()
endforeach()

# the control handles: line by line
foreach(f IN LISTS tests)
  file(STRINGS "${f}" lines REGEX "V4l2Controls[ >]*\\(|V4l2Controls [a-z_]+\\(|open_camera_controls\\(")
  foreach(l IN LISTS lines)
    if(NOT l MATCHES "node\\.io\\(\\)|\"/dev/video-depz-none\"")
      list(APPEND problems "${f}: a control handle not on a stand-in: ${l}")
    endif()
  endforeach()
endforeach()

# the examples
file(READ "${NATIVE}/examples/CMakeLists.txt" examples_cmake)
file(GLOB examples "${NATIVE}/examples/*.c" "${NATIVE}/examples/*.cpp")
if(CONTRACTS AND IS_DIRECTORY "${CONTRACTS}/sdk/examples")
  file(GLOB contract_examples "${CONTRACTS}/sdk/examples/*.c" "${CONTRACTS}/sdk/examples/*.cpp")
  list(APPEND examples ${contract_examples})
endif()
foreach(f IN LISTS examples)
  file(READ "${f}" text)
  if(NOT text MATCHES "depz_scan_cameras|depz_find_camera|depz::scan_cameras|depz::find_camera")
    continue()
  endif()
  get_filename_component(stem "${f}" NAME_WE)
  if(examples_cmake MATCHES "depz_example\\(${stem}[ )]")
    list(APPEND problems "${f}: scans for cameras and is a depz_example() (a test in every build)")
  endif()
  string(FIND "${examples_cmake}" "add_test(NAME example.${stem} " at)
  if(at GREATER_EQUAL 0)
    string(SUBSTRING "${examples_cmake}" 0 ${at} before)
    string(FIND "${before}" "if(" last REVERSE)
    set(cond "")
    if(last GREATER_EQUAL 0)
      string(SUBSTRING "${before}" ${last} -1 cond)
      string(FIND "${cond}" "\n" eol)
      string(SUBSTRING "${cond}" 0 ${eol} cond)
    endif()
    if(NOT cond MATCHES "NOT DEPZ_WITH_PRIVATE")
      list(APPEND problems "${f}: scans for cameras: its test example.${stem} is not in an if() with NOT DEPZ_WITH_PRIVATE")
    endif()
  endif()
endforeach()

if(problems)
  list(JOIN problems "\n  " text)
  message(FATAL_ERROR "the hardware gate:\n  ${text}")
endif()
list(LENGTH tests n_tests)
list(LENGTH examples n_examples)
message(STATUS "hardware gate: ${n_tests} test sources and ${n_examples} examples, every camera reach gated")
