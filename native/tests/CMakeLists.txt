# SPDX-License-Identifier: Apache-2.0
#
# ctest: the C ABI tests, the export check, the examples (examples/), and the
# parity harness when contracts/ is there.
include(${PROJECT_SOURCE_DIR}/cmake/Dependencies.cmake)

add_executable(abi_tests abi_tests.cpp)
target_link_libraries(abi_tests PRIVATE depz_depth depz_doctest depz_warnings)
# src/: the internal headers some tests reach (not installed)
target_include_directories(abi_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(abi_tests PRIVATE DEPZ_TEST_WITH_PRIVATE=$<BOOL:${DEPZ_WITH_PRIVATE}>
                           DEPZ_SDK_VERSION="${DEPZ_VERSION}")
add_test(NAME abi COMMAND abi_tests)
# RUN_SERIAL here and below: upper limits on the clock, which other tests beside it bend
# 40 s of it are waits (17 s: the offline download tries again; 8 s more on Windows, where a refused port takes 2 s)
set_tests_properties(abi PROPERTIES LABELS abi TIMEOUT 120 RUN_SERIAL TRUE)

# The view window through the C ABI (contracts/view/view_vectors.json, a pipeline's view scope).
add_executable(abi_view abi_view.cpp)
target_link_libraries(abi_view PRIVATE depz_depth depz_doctest depz_json depz_warnings)
target_compile_definitions(abi_view PRIVATE DEPZ_TEST_WITH_PRIVATE=$<BOOL:${DEPZ_WITH_PRIVATE}>)
add_test(NAME abi.view COMMAND abi_view)
# RUN_SERIAL: it compares frame rates (while the window turns vs before), which other tests
# running beside it on a few cores bend (run 49014481611: 0.5x missed under ctest -j 4)
set_tests_properties(abi.view PROPERTIES LABELS abi TIMEOUT 300 RUN_SERIAL TRUE
  ENVIRONMENT "DEPZ_CONTRACTS_DIR=$<$<BOOL:${DEPZ_CONTRACTS_DIR}>:${DEPZ_CONTRACTS_DIR}>")

# depz.hpp's C++ wrappers (cameras, calibration, models, engines, controls, recalibration):
# on a program's own source, and on the contract's recording when contracts/ is there.
add_executable(cpp_wrappers cpp_wrappers.cpp)
target_link_libraries(cpp_wrappers PRIVATE depz_depth depz_doctest depz_json depz_warnings)
target_compile_definitions(cpp_wrappers PRIVATE DEPZ_TEST_WITH_PRIVATE=$<BOOL:${DEPZ_WITH_PRIVATE}>)
add_test(NAME abi.cpp COMMAND cpp_wrappers)
set_tests_properties(abi.cpp PROPERTIES LABELS abi TIMEOUT 120
  ENVIRONMENT "DEPZ_CONTRACTS_DIR=$<$<BOOL:${DEPZ_CONTRACTS_DIR}>:${DEPZ_CONTRACTS_DIR}>")

# Recordings through the C ABI: replay, the pipeline's worker, a recording of a replay.
add_executable(abi_recording abi_recording.cpp)
target_link_libraries(abi_recording PRIVATE depz_depth depz_doctest depz_json depz_warnings)
if(MSVC)
  target_compile_options(abi_recording PRIVATE /bigobj)  # more sections than a plain object file holds (ARM64: C1128)
endif()
# a live camera recorded through the source's stand_in seam (base/objects.hpp; the camera
# specifications: depz_timing)
target_link_libraries(abi_recording PRIVATE depz::internal depz_timing)
target_compile_definitions(abi_recording PRIVATE DEPZ_TEST_WITH_PRIVATE=$<BOOL:${DEPZ_WITH_PRIVATE}>)
# On the contract's recordings: not in the open tree alone (contracts/ is not published).
if(EXISTS "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv")
  # The cases that wait out real timeouts (a command's 10 s, twice; a setter's 2 s; stop's 5 s; the metrics'
  # windows) are tests of their own, so ctest runs
  # them beside each other and beside the rest instead of one after the other in one
  # process (about 45 s of deliberate waiting).
  set(_rec_slow_commands "a pipeline's commands*")
  set(_rec_slow_wedged "a pipeline's setters on a wedged worker*,stop gives up on a wedged worker*")
  set(_rec_slow_metrics "metrics:*")
  # OpenCV's pool started by the library's own threads: a process of its own (its first parallel call)
  set(_rec_pools "the library's pools: OpenCV*")
  add_test(NAME abi.recording COMMAND abi_recording
    "-tce=${_rec_slow_commands},${_rec_slow_wedged},${_rec_slow_metrics},${_rec_pools}")
  add_test(NAME abi.recording.pools COMMAND abi_recording "-tc=${_rec_pools}")
  add_test(NAME abi.recording.commands.withdrawn COMMAND abi_recording
    "-tc=${_rec_slow_commands}" "-sc=not taken within 10 s*")
  add_test(NAME abi.recording.commands.executing COMMAND abi_recording
    "-tc=${_rec_slow_commands}" "-sc=taken? then longer*")
  add_test(NAME abi.recording.commands.rest COMMAND abi_recording
    "-tc=${_rec_slow_commands}" "-sce=not taken within 10 s*,taken? then longer*")
  add_test(NAME abi.recording.wedged COMMAND abi_recording "-tc=${_rec_slow_wedged}")
  add_test(NAME abi.recording.metrics COMMAND abi_recording "-tc=${_rec_slow_metrics}")
  set_tests_properties(abi.recording abi.recording.commands.withdrawn abi.recording.commands.executing
    abi.recording.commands.rest abi.recording.wedged abi.recording.metrics abi.recording.pools
    PROPERTIES LABELS abi TIMEOUT 120 ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
  # The rest is ~65 cases of real work (decoding, rectifying, recording the tiny recordings): about
  # 20 s of CPU in an ASan + UBSan Debug build, 31 s alone on the PC, 56 s in CI, and over 120 s
  # while the runner's machine was at load 40 (2026-12-23, the 0.6.1 run). Its waits are event
  # waits; the time is the work's, so it has more room than the other parts.
  set_tests_properties(abi.recording PROPERTIES TIMEOUT 300)
endif()

# A live camera that stops sending, or starts without JPEG headers, on a stand-in stream (the source's stand_in seam).
add_executable(abi_live_stream abi_live_stream.cpp)
target_link_libraries(abi_live_stream PRIVATE depz depz_doctest depz_json depz_opencv depz_warnings depz::internal
  depz_timing)
add_test(NAME abi.live-stream COMMAND abi_live_stream)
set_tests_properties(abi.live-stream PROPERTIES LABELS abi TIMEOUT 120)

# The conformance suite (contracts/sdk/conformance/) through the C ABI: the consumer "c"
# (conformance) and, through depz.hpp's wrappers, "cpp" (conformance_cpp). Each run appends the
# scenario IDs it asserted to $DEPZ_VECTOR_SEEN, here a file of its own in the build folder:
# seen-c.txt, seen-cpp.txt, which the coverage gate reads after ctest (make test-native, which
# removes them before; tools/conformance/check_coverage.py).
foreach(_conf conformance conformance_cpp)
  add_executable(${_conf} conformance.cpp)
  target_link_libraries(${_conf} PRIVATE depz_depth depz_doctest depz_json depz_miniz depz_warnings ${CMAKE_DL_LIBS})
  target_compile_definitions(${_conf} PRIVATE DEPZ_TEST_WITH_PRIVATE=$<BOOL:${DEPZ_WITH_PRIVATE}>
                             DEPZ_CONFORMANCE_CPP=$<STREQUAL:${_conf},conformance_cpp>)
endforeach()
if(EXISTS "${DEPZ_CONTRACTS_DIR}/sdk/conformance/MANIFEST.json")
  add_test(NAME abi.conformance COMMAND conformance)
  add_test(NAME abi.conformance.cpp COMMAND conformance_cpp)
  # PROCESSORS here and below: their golden cases run neural models on ONNX Runtime's threads (it
  # takes the machine's cores): ctest -j<n> starts so many fewer tests beside them
  # (100 s; under the sanitizers 260 s on an otherwise free server, more beside other work)
  set_tests_properties(abi.conformance PROPERTIES LABELS abi TIMEOUT 900 PROCESSORS 4
    ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR};DEPZ_VECTOR_SEEN=${PROJECT_BINARY_DIR}/seen-c.txt")
  set_tests_properties(abi.conformance.cpp PROPERTIES LABELS abi TIMEOUT 900 PROCESSORS 4
    ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR};DEPZ_VECTOR_SEEN=${PROJECT_BINARY_DIR}/seen-cpp.txt")
endif()

# The source's pump, generic over the kinds: counters, anchors, fan-out (sources.h).
add_executable(abi_source_calls abi_source_calls.cpp)
target_link_libraries(abi_source_calls PRIVATE depz_depth depz_doctest depz_warnings depz::internal depz_timing)
target_compile_definitions(abi_source_calls PRIVATE DEPZ_TEST_WITH_PRIVATE=$<BOOL:${DEPZ_WITH_PRIVATE}>)
if(EXISTS "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv")
  add_test(NAME abi.source-calls COMMAND abi_source_calls)
  set_tests_properties(abi.source-calls PROPERTIES LABELS abi TIMEOUT 120
    ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
  # the last reference released inside the source's own fan-out: each in its own process
  foreach(kind recording camera)
    add_test(NAME abi.source-released-in-fanout-${kind}
      COMMAND abi_source_calls --no-skip "--test-case=released in its fan-out: a*${kind}")
    set_tests_properties(abi.source-released-in-fanout-${kind} PROPERTIES LABELS abi TIMEOUT 60
      ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
  endforeach()
  add_test(NAME abi.source-refused-in-fanout COMMAND abi_source_calls --no-skip "--test-case=refused in its fan-out*")
  set_tests_properties(abi.source-refused-in-fanout PROPERTIES LABELS abi TIMEOUT 60
    ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
endif()

# Online recalibration through the C ABI on a program's own live camera: wall-clock waits, so a long timeout.
add_executable(abi_recalibration abi_recalibration.cpp abi_recalibration_wrappers.cpp)
target_link_libraries(abi_recalibration PRIVATE depz depz_doctest depz_json depz_warnings)
# the source vtable's calibration callback through base/objects.hpp's inline adapter, until
# the field comes with the header (as abi_recording)
target_link_libraries(abi_recalibration PRIVATE depz::internal)
if(DEPZ_WITH_PRIVATE)
  add_test(NAME abi.recalibration COMMAND abi_recalibration)
  set_tests_properties(abi.recalibration PROPERTIES LABELS abi TIMEOUT 900 RUN_SERIAL TRUE)
  # the test-only stand-in camera alone (DEPZ_TEST_STAND_IN_CAMERA): quick, also under the sanitizers
  add_test(NAME abi.stand-in-camera COMMAND abi_recalibration "-tc=the test-only stand-in camera*")
  set_tests_properties(abi.stand-in-camera PROPERTIES LABELS abi TIMEOUT 120)

  # The same through the closed part's test seams (fakes: a camera's correction store, a busy pipeline, a
  # measurement that crashes;
  # native-private/tests/recal_test_hooks.hpp). The seams are not exported: this program
  # links libdepz's code itself (static, DEPZ_STATIC) with the closed part, and drives it
  # through depz_* calls as any program; the seams only stage the case.
  list(TRANSFORM DEPZ_BASE_SOURCES PREPEND "${PROJECT_SOURCE_DIR}/" OUTPUT_VARIABLE _depz_base_abs)
  add_executable(abi_recalibration_hooks abi_recalibration_hooks.cpp ${_depz_base_abs})
  target_compile_definitions(abi_recalibration_hooks PRIVATE DEPZ_BUILDING_DEPZ DEPZ_STATIC)
  target_include_directories(abi_recalibration_hooks PRIVATE ${DEPZ_PRIVATE_DIR}/tests)
  target_link_libraries(abi_recalibration_hooks PRIVATE depz_headers depz::internal depz_capture depz_timing
                        depz_classical depz_controls depz_private_base depz_private_recalibration
                        depz_private_calibration depz_doctest depz_json depz_warnings)
  # Without the cases over contract vectors: parity.recalibration-reset and parity.recalibration-stored-correction
  # (below) run those of this program, by the same names and counted (30 s, alone: once is enough)
  add_test(NAME abi.recalibration-hooks COMMAND abi_recalibration_hooks "-tce=*_vectors.json)*")
  # DEPZ_CONTRACTS_DIR: the contract's recording (a correction on a paused replay)
  set_tests_properties(abi.recalibration-hooks PROPERTIES LABELS abi TIMEOUT 900 RUN_SERIAL TRUE
    ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")

  # The calibration website seen from a program's calls. The program's own getaddrinfo and connect
  # stand in for the system's in libcurl (exported from the executable): Linux only
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(abi_calibration_web abi_calibration_web.cpp)
    set_target_properties(abi_calibration_web PROPERTIES ENABLE_EXPORTS TRUE)
    target_link_libraries(abi_calibration_web PRIVATE depz depz_doctest depz_json depz_warnings depz::internal
                          ${CMAKE_DL_LIBS})
    add_test(NAME abi.calibration-web COMMAND abi_calibration_web)
    set_tests_properties(abi.calibration-web PROPERTIES LABELS abi TIMEOUT 120
                         ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
  endif()

  # App-provided cameras over a stand-in USB device (the usbfs backend's test seam,
  # usbfs::testing; contracts/usbfs/vectors.json app_scan): linked as above, Linux only
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND EXISTS "${DEPZ_CONTRACTS_DIR}/usbfs/vectors.json")
    add_executable(abi_app_cameras abi_app_cameras.cpp ${_depz_base_abs})
    target_compile_definitions(abi_app_cameras PRIVATE DEPZ_BUILDING_DEPZ DEPZ_STATIC)
    target_link_libraries(abi_app_cameras PRIVATE depz_headers depz::internal depz_capture depz_timing
                          depz_classical depz_controls depz_private_base depz_private_recalibration
                          depz_private_calibration depz_doctest depz_json depz_warnings)
    add_test(NAME abi.app-cameras COMMAND abi_app_cameras)
    set_tests_properties(abi.app-cameras PROPERTIES LABELS abi TIMEOUT 120
                         ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
  endif()
  # ... which libdepz has in a build of the tests without exporting them, and no client names
  # (the SDK's public headers, the language SDKs); make_dist.py verify: a shipped one has none
  set(_depz_clients ${PROJECT_SOURCE_DIR}/include)
  foreach(client python python-depth python-inference csharp unity java rust swift android ts)
    if(IS_DIRECTORY "${PROJECT_SOURCE_DIR}/../depz-camera-sdk-${client}")
      list(APPEND _depz_clients "${PROJECT_SOURCE_DIR}/../depz-camera-sdk-${client}")
    endif()
  endforeach()
  set(_depz_nm "")
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(_depz_nm -DNM=${CMAKE_NM} -DUSBFS=1)
  endif()
  string(REPLACE ";" "|" _depz_clients_arg "${_depz_clients}")  # one argument (the script splits it)
  add_test(NAME exports.recal-test-seams
    COMMAND ${CMAKE_COMMAND} -DLIB=$<TARGET_FILE:depz> ${_depz_nm} "-DCLIENTS=${_depz_clients_arg}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_test_seams.cmake)
  set_tests_properties(exports.recal-test-seams PROPERTIES LABELS abi)
endif()

# The Linux capture: without a camera, and a short stream with DEPZ_TEST_CAMERA.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(unit_capture unit_capture.cpp)
  target_link_libraries(unit_capture PRIVATE depz_capture depz_doctest depz_warnings)
  add_test(NAME unit.capture COMMAND unit_capture)
  set_tests_properties(unit.capture PROPERTIES LABELS unit TIMEOUT 60)
  # A recording survives what stops it (R10 H-1, H-5): start, a full disk, a killed process.
  add_executable(unit_recorder unit_recorder.cpp)
  target_link_libraries(unit_recorder PRIVATE depz_capture depz_doctest depz_warnings)
  add_test(NAME unit.recorder COMMAND unit_recorder)
  set_tests_properties(unit.recorder PROPERTIES LABELS unit TIMEOUT 120)
endif()

# Who shares a camera's USB bus, from a sysfs tree of the test's own with a camera's real descriptors.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND EXISTS "${DEPZ_CONTRACTS_DIR}/usbfs/vectors.json")
  add_executable(unit_usb_bus unit_usb_bus.cpp)
  target_link_libraries(unit_usb_bus PRIVATE depz_capture depz_doctest depz_json depz_warnings)
  add_test(NAME unit.usb-bus COMMAND unit_usb_bus)
  set_tests_properties(unit.usb-bus PROPERTIES LABELS unit TIMEOUT 60
                       ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
endif()

# A camera's JPEG decoded in strips on several threads against one piece, byte for byte.
add_executable(unit_decode_strips unit_decode_strips.cpp)
target_link_libraries(unit_decode_strips PRIVATE depz_capture depz_doctest depz_warnings)
add_test(NAME unit.decode-strips COMMAND unit_decode_strips)
set_tests_properties(unit.decode-strips PROPERTIES LABELS unit TIMEOUT 60)

# A right eye without rows against hard good scenes, as JPEGs.
add_executable(unit_right_eye_check unit_right_eye_check.cpp)
target_link_libraries(unit_right_eye_check PRIVATE depz_capture depz_doctest depz_warnings)
add_test(NAME unit.right-eye-check COMMAND unit_right_eye_check)
set_tests_properties(unit.right-eye-check PROPERTIES LABELS unit TIMEOUT 60)

# The capture's pump over the stream interface with a stand-in stream: every system.
add_executable(unit_capture_stream unit_capture_stream.cpp)
target_link_libraries(unit_capture_stream PRIVATE depz_capture depz_doctest depz_warnings)
add_test(NAME unit.capture_stream COMMAND unit_capture_stream)
set_tests_properties(unit.capture_stream PROPERTIES LABELS unit TIMEOUT 60)

# The usbfs backend's stream over a stand-in for the kernel (this program's own ioctl and poll, set by the
# linker: the backend itself has no seam for it): transfers refused for a lack of memory, a stop, an unplugged camera.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND EXISTS "${DEPZ_CONTRACTS_DIR}/usbfs/vectors.json")
  add_executable(unit_usb_stream unit_usb_stream.cpp)
  target_link_libraries(unit_usb_stream PRIVATE depz_capture depz_doctest depz_json depz_warnings)
  target_link_options(unit_usb_stream PRIVATE -Wl,--wrap=ioctl -Wl,--wrap=poll -Wl,--wrap=__poll_chk)
  add_test(NAME unit.usb-stream COMMAND unit_usb_stream)
  set_tests_properties(unit.usb-stream PROPERTIES LABELS unit TIMEOUT 120
                       ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
endif()

# The camera clock's node (UVC metadata) over a stand-in for the kernel, as unit_usb_stream: its buffers, the
# pairing with the frames by their stamps, the node found in a sysfs tree of the test's own.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(unit_uvc_meta unit_uvc_meta.cpp)
  target_link_libraries(unit_uvc_meta PRIVATE depz_capture depz_doctest depz_warnings)
  target_link_options(unit_uvc_meta PRIVATE -Wl,--wrap=ioctl -Wl,--wrap=poll -Wl,--wrap=__poll_chk)
  add_test(NAME unit.uvc-meta COMMAND unit_uvc_meta)
  set_tests_properties(unit.uvc-meta PROPERTIES LABELS unit TIMEOUT 60)
endif()

# The rectification's own kernel (ARM64) against cv::remap, byte for byte.
add_executable(unit_remap_bgr unit_remap_bgr.cpp)
target_link_libraries(unit_remap_bgr PRIVATE depz_capture depz_doctest depz_warnings)
add_test(NAME unit.remap-bgr COMMAND unit_remap_bgr)
set_tests_properties(unit.remap-bgr PROPERTIES LABELS unit TIMEOUT 60)

# A grabbed frame's pictures: decodes and copies counted, every system.
add_executable(unit_frame_pictures unit_frame_pictures.cpp)
target_link_libraries(unit_frame_pictures PRIVATE depz_capture depz_doctest depz_warnings)
add_test(NAME unit.frame_pictures COMMAND unit_frame_pictures)
set_tests_properties(unit.frame_pictures PROPERTIES LABELS unit TIMEOUT 60)

# The test-only stand-in camera (DEPZ_TEST_STAND_IN_CAMERA) on its own: no device, no capture
# library, every system (label unit: also the macOS and Windows native runs). The contract's
# recordings when contracts/ is there (the open tree alone: the cases without them).
add_executable(unit_stand_in_camera unit_stand_in_camera.cpp)
target_link_libraries(unit_stand_in_camera PRIVATE depz_capture depz_doctest depz_json depz_warnings)
add_test(NAME unit.stand-in-camera COMMAND unit_stand_in_camera)
set_tests_properties(unit.stand-in-camera PROPERTIES LABELS unit TIMEOUT 60
  ENVIRONMENT "DEPZ_CONTRACTS_DIR=$<$<BOOL:${DEPZ_CONTRACTS_DIR}>:${DEPZ_CONTRACTS_DIR}>")

# The realtime replay's pump: a pause that lands while it makes a frame and a pacing wait that wakes late
# (test_a_paced_replay_woken_late_keeps_the_recorded_gap_to_the_next_frame), on the
# contract's recordings.
add_executable(unit_frame_block unit_frame_block.cpp)
target_link_libraries(unit_frame_block PRIVATE depz_capture depz_doctest depz_warnings)
if(EXISTS "${DEPZ_CONTRACTS_DIR}/frame-block/captures.json")
  add_test(NAME unit.frame_block COMMAND unit_frame_block)
  set_tests_properties(unit.frame_block PROPERTIES LABELS unit TIMEOUT 120
    ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
endif()

add_executable(unit_replay_pump unit_replay_pump.cpp)
target_link_libraries(unit_replay_pump PRIVATE depz_capture depz_doctest depz_warnings)
if(EXISTS "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv")
  add_test(NAME unit.replay_pump COMMAND unit_replay_pump)
  set_tests_properties(unit.replay_pump PROPERTIES LABELS unit TIMEOUT 60 RUN_SERIAL TRUE
    ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
endif()

# A source's camera controls (the pipeline's camera scope and the source's own) and its
# initial controls over a stand-in control handle: every system.
add_executable(unit_camera_scope unit_camera_scope.cpp)
target_link_libraries(unit_camera_scope PRIVATE depz_capture depz_doctest depz_warnings)
add_test(NAME unit.camera_scope COMMAND unit_camera_scope)
set_tests_properties(unit.camera_scope PROPERTIES LABELS unit TIMEOUT 60)

# macOS capture's rules without the system (FFmpeg's avfoundation): every system.
add_executable(unit_avf_rules unit_avf_rules.cpp)
target_link_libraries(unit_avf_rules PRIVATE depz_capture depz_doctest depz_warnings)
add_test(NAME unit.avf_rules COMMAND unit_avf_rules)
set_tests_properties(unit.avf_rules PROPERTIES LABELS unit TIMEOUT 60)

# macOS: the AVFoundation layer against the system, without a camera (DEPZ_TEST_CAMERA_MAC: one).
if(APPLE)
  add_executable(unit_avf_system unit_avf_system.cpp)
  target_link_libraries(unit_avf_system PRIVATE depz_capture depz_doctest depz_warnings)
  add_test(NAME unit.avf_system COMMAND unit_avf_system)
  set_tests_properties(unit.avf_system PROPERTIES LABELS unit TIMEOUT 120)
endif()

# The open timing code where the vectors do not reach (pynum, the frame timer
# without a family model) and, with the closed part, its geometry (refusals,
# rollback, canvases): unit tests.
add_executable(unit_timing unit_timing.cpp)
target_link_libraries(unit_timing PRIVATE depz_timing depz_doctest depz_warnings)
add_test(NAME unit.timing COMMAND unit_timing)
set_tests_properties(unit.timing PROPERTIES LABELS unit TIMEOUT 60)
# The open geometry, timing model, frame-info ring, camera catalog and depth
# maths against small recorded cases (open_fixtures.inc, written by tools/native/make_open_fixtures.py): they
# need no contracts/.
# The camera controls' rules apart from the system (DirectShow's flags, the UVC
# requests): stand-ins, every system.
add_executable(unit_camera_controls unit_camera_controls.cpp)
target_link_libraries(unit_camera_controls PRIVATE depz_capture depz_doctest depz_warnings)
add_test(NAME unit.camera-controls COMMAND unit_camera_controls)
set_tests_properties(unit.camera-controls PROPERTIES LABELS unit TIMEOUT 60)

# macOS's controls apart from the system (the transfer over IOUSBHost's request,
# the opening rule, the storage controls across a new handle): stand-ins, every system.
add_executable(unit_darwin_controls unit_darwin_controls.cpp)
target_link_libraries(unit_darwin_controls PRIVATE depz_capture depz_doctest depz_warnings)
add_test(NAME unit.darwin-controls COMMAND unit_darwin_controls)
set_tests_properties(unit.darwin-controls PROPERTIES LABELS unit TIMEOUT 60)

add_executable(unit_open unit_open.cpp)
target_link_libraries(unit_open PRIVATE depz_timing depz_classical depz_doctest depz_json depz_warnings)
target_include_directories(unit_open PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME unit.open COMMAND unit_open)
set_tests_properties(unit.open PROPERTIES LABELS unit TIMEOUT 60)
if(DEPZ_WITH_PRIVATE)
  add_executable(unit_geometry ${DEPZ_PRIVATE_DIR}/tests/unit_geometry.cpp)
  target_link_libraries(unit_geometry PRIVATE depz_timing depz_private_geometry depz_doctest depz_warnings)
  target_include_directories(unit_geometry PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/parity)  # finite_compare.hpp
  add_test(NAME unit.geometry COMMAND unit_geometry ${DEPZ_CONTRACTS_DIR})
  set_tests_properties(unit.geometry PROPERTIES LABELS unit TIMEOUT 60)
  # whether the two eyes see anything in common: the rule on painted pairs, and a running pipeline's answer
  add_executable(unit_common_sight ${DEPZ_PRIVATE_DIR}/tests/unit_common_sight.cpp)
  target_link_libraries(unit_common_sight PRIVATE depz_private_common_sight depz_doctest depz_warnings)
  add_test(NAME unit.common-sight COMMAND unit_common_sight)
  set_tests_properties(unit.common-sight PROPERTIES LABELS unit TIMEOUT 600)  # a minute or two under the sanitizers
  add_executable(abi_eyes_view ${DEPZ_PRIVATE_DIR}/tests/abi_eyes_view.cpp)
  target_link_libraries(abi_eyes_view PRIVATE depz depz_inference depz_depth depz::internal depz_doctest depz_warnings)
  add_test(NAME abi.eyes-view COMMAND abi_eyes_view)
  set_tests_properties(abi.eyes-view PROPERTIES LABELS abi TIMEOUT 900)  # it counts looks, not seconds
  # where the SDK's automatic exposure is offered, and that the camera's own stays elsewhere
  add_executable(unit_auto_exposure_offered ${DEPZ_PRIVATE_DIR}/tests/unit_auto_exposure_offered.cpp)
  target_link_libraries(unit_auto_exposure_offered PRIVATE depz_private_auto_exposure depz_doctest depz_warnings)
  add_test(NAME unit.auto-exposure-offered COMMAND unit_auto_exposure_offered)
  set_tests_properties(unit.auto-exposure-offered PROPERTIES LABELS unit TIMEOUT 60)
  # the SDK's automatic exposure: its driver on a fake control handle, its thread and locks
  add_executable(unit_auto_exposure ${DEPZ_PRIVATE_DIR}/tests/unit_auto_exposure.cpp)
  target_link_libraries(unit_auto_exposure PRIVATE depz_private_auto_exposure depz_doctest depz_warnings)
  if(NOT WIN32)  # not offered on Windows, and these two (here and below) use Linux's exposure values
    add_test(NAME unit.auto-exposure COMMAND unit_auto_exposure)
    set_tests_properties(unit.auto-exposure PROPERTIES LABELS unit TIMEOUT 120)
  endif()
  if(EXISTS "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv")
    # and through the public interface, on the stand-in camera
    add_executable(abi_auto_exposure ${DEPZ_PRIVATE_DIR}/tests/abi_auto_exposure.cpp)
    target_link_libraries(abi_auto_exposure PRIVATE depz depz_doctest depz_json depz_warnings)
    if(NOT WIN32)
      add_test(NAME abi.auto-exposure COMMAND abi_auto_exposure)
      set_tests_properties(abi.auto-exposure PROPERTIES LABELS abi TIMEOUT 120
        ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
    endif()
    add_executable(abi_white_balance ${DEPZ_PRIVATE_DIR}/tests/abi_white_balance.cpp)
    target_link_libraries(abi_white_balance PRIVATE depz depz_doctest depz_json depz_warnings)
    add_test(NAME abi.white-balance COMMAND abi_white_balance)
    set_tests_properties(abi.white-balance PROPERTIES LABELS abi TIMEOUT 120
      ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")
  endif()
  # a locked white balance: the order of its writes
  add_executable(unit_white_balance ${DEPZ_PRIVATE_DIR}/tests/unit_white_balance.cpp)
  target_link_libraries(unit_white_balance PRIVATE depz_private_white_balance depz_doctest depz_warnings)
  add_test(NAME unit.white-balance COMMAND unit_white_balance)
  set_tests_properties(unit.white-balance PROPERTIES LABELS unit TIMEOUT 60)
endif()

# No test reaches an attached camera without its variable's leave (the flash read
# of a build with the closed part sends requests to the camera): by the sources' text.
add_test(NAME hardware_gate
  COMMAND ${CMAKE_COMMAND} -DNATIVE=${PROJECT_SOURCE_DIR} -DPRIVATE=${DEPZ_PRIVATE_DIR}
          -DCONTRACTS=${DEPZ_CONTRACTS_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/hardware_gate.cmake)
set_tests_properties(hardware_gate PROPERTIES LABELS abi)

# The classical matchers and the disparity rules where the vectors do not reach
# (refusals, reuse between calls, strides, the coercion's edges).
# The cross-process file lock of the downloads (flock; LockFileEx on Windows): on every platform.
add_executable(unit_file_lock unit_file_lock.cpp)
target_link_libraries(unit_file_lock PRIVATE depz_engines_core depz depz_doctest depz_json depz_warnings)
add_test(NAME unit.file_lock COMMAND unit_file_lock)
set_tests_properties(unit.file_lock PROPERTIES LABELS unit TIMEOUT 60)

# The camera's write lock (flock; LockFileEx on Windows): the contract's key vectors, shared and
# exclusive holds, a holder that dies (POSIX), the lock files' rules.
add_executable(unit_camera_lock unit_camera_lock.cpp)
target_link_libraries(unit_camera_lock PRIVATE depz_capture depz_internal depz_doctest depz_json depz_warnings)
add_test(NAME unit.camera_lock COMMAND unit_camera_lock)
set_tests_properties(unit.camera_lock PROPERTIES LABELS unit TIMEOUT 60
  ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}")

# The Windows device lists' parsing (REG_MULTI_SZ, instance ids, DEVPROP strings): on every
# system; with the devices themselves on Windows (read only: no device is opened).
add_executable(unit_windows_enum unit_windows_enum.cpp)
target_link_libraries(unit_windows_enum PRIVATE depz_capture depz_doctest depz_warnings)
add_test(NAME unit.windows_enum COMMAND unit_windows_enum)
set_tests_properties(unit.windows_enum PROPERTIES LABELS unit TIMEOUT 120)

# An environment variable set while other threads read the environment (common/environment.hpp).
if(NOT WIN32)
  find_package(Threads REQUIRED)
  add_executable(unit_environment unit_environment.cpp)
  target_include_directories(unit_environment PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
  target_link_libraries(unit_environment PRIVATE depz_doctest depz_warnings Threads::Threads)
  add_test(NAME unit.environment COMMAND unit_environment)
  set_tests_properties(unit.environment PROPERTIES LABELS unit TIMEOUT 120)
endif()

# UTF-8 paths and environment (common/u8path.hpp) and the file code on a folder named
# outside every ANSI code page: on every platform (the point is Windows).
add_executable(unit_u8path unit_u8path.cpp)
target_link_libraries(unit_u8path PRIVATE depz_engines_core depz_capture depz depz_doctest depz_json depz_warnings)
add_test(NAME unit.u8path COMMAND unit_u8path)
set_tests_properties(unit.u8path PROPERTIES LABELS unit TIMEOUT 60)

# The HTTP stack's decisions (src/net/http: statuses, sizes, redirects, WinHTTP's error
# codes) on every system; with DEPZ_TEST_HTTPS=1 on Windows and Android, WinHTTP / the bundled libcurl against the network
# (reads only).
add_executable(unit_http unit_http.cpp)
target_link_libraries(unit_http PRIVATE depz_engines_core depz depz_doctest depz_json depz_warnings)
add_test(NAME unit.http COMMAND unit_http)
set_tests_properties(unit.http PROPERTIES LABELS unit TIMEOUT 120)

# The download client against a local HTTP server (tests/http_test_server.hpp), the same cases on
# every system: a body, Range resume, a server that ignores the Range, HTTP errors, a transfer
# cut short, a refused connection, a redirect to http:// refused, an unreachable proxy
# (HTTPS_PROXY), abort; the model download over http (resolver, sha256, a cut transfer).
# What a call tells of itself, what is printed of it (contracts/sdk/progress_vectors.json), the start times.
if(EXISTS "${DEPZ_CONTRACTS_DIR}/sdk/progress_vectors.json")
  # its own copy of the printed text; the function libdepz exports under another name in it (MSVC: twice defined)
  add_library(depz_progress_print_here OBJECT ../src/base/progress_print.cpp)
  target_compile_definitions(depz_progress_print_here PRIVATE DEPZ_BUILDING_DEPZ DEPZ_STATIC
    depz_progress_print=depz_progress_print_here)
  target_link_libraries(depz_progress_print_here PRIVATE depz_engines_core depz_json depz_warnings)
  add_executable(unit_progress unit_progress.cpp $<TARGET_OBJECTS:depz_progress_print_here>)
  target_link_libraries(unit_progress PRIVATE depz_engines_core depz depz_doctest depz_json depz_warnings)
  target_compile_definitions(unit_progress PRIVATE DEPZ_CONTRACTS_DIR="${DEPZ_CONTRACTS_DIR}")
  add_test(NAME unit.progress COMMAND unit_progress)
  set_tests_properties(unit.progress PROPERTIES LABELS unit TIMEOUT 60)
endif()

add_executable(unit_http_local unit_http_local.cpp)
target_link_libraries(unit_http_local PRIVATE depz_engines_core depz depz_doctest depz_json depz_warnings ${CMAKE_DL_LIBS})
set_target_properties(unit_http_local PROPERTIES ENABLE_EXPORTS ON)  # its getaddrinfo, for the system's libcurl
if(WIN32)
  target_link_libraries(unit_http_local PRIVATE ws2_32)
endif()
add_test(NAME unit.http-local COMMAND unit_http_local)
set_tests_properties(unit.http-local PROPERTIES LABELS unit TIMEOUT 120 RUN_SERIAL TRUE)

add_executable(unit_classical unit_classical.cpp)
target_link_libraries(unit_classical PRIVATE depz_classical depz_doctest depz_warnings)
add_test(NAME unit.classical COMMAND unit_classical)
set_tests_properties(unit.classical PROPERTIES LABELS unit TIMEOUT 60)

# common/stage_geometry.hpp (header-only): needs the public headers and src/ only.
add_executable(unit_stage_geometry unit_stage_geometry.cpp)
target_include_directories(unit_stage_geometry PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../include ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(unit_stage_geometry PRIVATE depz_doctest depz_warnings)
add_test(NAME unit.stage_geometry COMMAND unit_stage_geometry)
set_tests_properties(unit.stage_geometry PROPERTIES LABELS unit TIMEOUT 60)

# The pipeline's frames in flight (N5): a stand-in asynchronous stage (base/async_stage.hpp).
add_executable(unit_pipeline_in_flight unit_pipeline_in_flight.cpp
  unit_pipeline_take_time.cpp)  # when a picture is taken while the engine is busy: a stand-in camera, engine and clock
target_link_libraries(unit_pipeline_in_flight PRIVATE depz_depth depz_internal depz_doctest depz_warnings)
target_include_directories(unit_pipeline_in_flight PRIVATE ${PROJECT_SOURCE_DIR}/src)
# It reaches into libdepz's objects (depz_stage::async, the pipeline's counters), whose type
# information is not exported: UBSan's vptr check would need it.
if("${CMAKE_CXX_FLAGS}" MATCHES "-fsanitize=")
  target_compile_options(unit_pipeline_in_flight PRIVATE -fno-sanitize=vptr)
endif()
# The interactions with a correction, a region and a photo: on the contract's recording.
if(DEPZ_WITH_PRIVATE AND EXISTS "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv")
  target_compile_definitions(unit_pipeline_in_flight PRIVATE DEPZ_TEST_RECORDING="${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv"
    DEPZ_TEST_WIRES="${DEPZ_CONTRACTS_DIR}/calibration/sdk_json_vectors.json")
endif()
add_test(NAME unit.pipeline_in_flight COMMAND unit_pipeline_in_flight)
set_tests_properties(unit.pipeline_in_flight PROPERTIES LABELS unit TIMEOUT 120 RUN_SERIAL TRUE)
# A program's asynchronous stage over the C ABI (depz_stage_vtable_t submit / wait / complete /
# cancel, parallel_runs): public API only.
add_executable(unit_pipeline_program_async_stage unit_pipeline_program_async_stage.cpp)
target_link_libraries(unit_pipeline_program_async_stage PRIVATE depz depz_doctest depz_warnings)
if(DEPZ_WITH_PRIVATE AND EXISTS "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv")  # the seek: on the contract's recording
  target_compile_definitions(unit_pipeline_program_async_stage PRIVATE DEPZ_TEST_RECORDING="${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv")
endif()
add_test(NAME unit.pipeline_program_async_stage COMMAND unit_pipeline_program_async_stage)
set_tests_properties(unit.pipeline_program_async_stage PROPERTIES LABELS unit TIMEOUT 120)
# A program that ends with a depth stage it never released: its model's runs end before the
# engine's runtime is torn down (on an RK3588's NPU a run left in librknnrt at exit hung the
# NPU, then SIGSEGV). Public API only; the stage on a recorded replay clip, a catalog
# model from this machine's model cache (label network). Skipped (77) where the engine does not run
# (rknn-npu: a Rockchip board with its NPU and the rknn pack; onnx-cpu: the cpu pack) and where the
# model is not in the cache.
# POSIX (posix_spawn).
set(_depz_exit_clip "${PROJECT_SOURCE_DIR}/../../tests/fixtures/sample_stereo.mkv")
if(NOT WIN32 AND DEPZ_WITH_PRIVATE AND EXISTS "${_depz_exit_clip}")
  add_executable(abi_exit_unreleased_stage abi_exit_unreleased_stage.c)
  target_link_libraries(abi_exit_unreleased_stage PRIVATE depz_depth depz_warnings)
  # onnx-cpu: a model of the golden cases (contracts/golden/manifest.json). The tests reach no site
  # (DEPZ_TEST_LOOPBACK_ONLY), and those are the models a test machine has: with another one the test
  # was skipped wherever nobody had downloaded it by hand.
  foreach(_run "rknn-npu;lite-any-stereo;v2-s-320x192;60" "onnx-cpu;lightstereo;s-sceneflow-opt-256x512;3")
    list(GET _run 0 _engine)
    list(GET _run 1 _model)
    list(GET _run 2 _variant)
    list(GET _run 3 _frames)
    add_test(NAME abi.exit-unreleased-stage.${_engine}
      COMMAND abi_exit_unreleased_stage "${_depz_exit_clip}" ${_engine} ${_model} ${_variant} ${_frames})
    set_tests_properties(abi.exit-unreleased-stage.${_engine} PROPERTIES LABELS "abi;network" TIMEOUT 300 PROCESSORS 4
      SKIP_RETURN_CODE 77)
  endforeach()
endif()
# A pipeline still running when the program ends: stopped in the program's exit handler, or not at all.
if(EXISTS "${_depz_exit_clip}")
  add_executable(abi_exit_running_pipeline abi_exit_running_pipeline.c)
  target_link_libraries(abi_exit_running_pipeline PRIVATE depz depz_warnings)
  add_test(NAME abi.exit-running-pipeline.handler COMMAND abi_exit_running_pipeline "${_depz_exit_clip}" handler)
  add_test(NAME abi.exit-running-pipeline.returns
    COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:abi_exit_running_pipeline>" "-DRECORDING=${_depz_exit_clip}"
            -DTIMES=40 -P "${CMAKE_CURRENT_SOURCE_DIR}/check_exit_repeats.cmake")
  set_tests_properties(abi.exit-running-pipeline.handler abi.exit-running-pipeline.returns PROPERTIES LABELS "abi" TIMEOUT 120)
endif()
# Windows: an exit handler waits for a thread at OpenCV's parallel work (depz_context_create, _WIN32).
if(WIN32)
  add_executable(abi_exit_handler_lock abi_exit_handler_lock.c)
  target_link_libraries(abi_exit_handler_lock PRIVATE depz depz_internal depz_warnings)
  add_test(NAME abi.exit-handler-lock COMMAND abi_exit_handler_lock)
  set_tests_properties(abi.exit-handler-lock PROPERTIES LABELS "abi" TIMEOUT 60)
endif()
# An exception of the SDK thrown in one image is caught by its type in another
# (src/common/visibility.hpp): a library built like the modules (hidden visibility, the
# version script on GNU ld) and a program, both with hidden visibility (on Windows both in
# this folder).
add_library(depz_test_cross_image SHARED cross_image/library.cpp)
target_compile_definitions(depz_test_cross_image PRIVATE DEPZ_TEST_CROSS_IMAGE_BUILDING)
target_link_libraries(depz_test_cross_image PRIVATE depz depz_internal depz_warnings)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(depz_test_cross_image PRIVATE "LINKER:--version-script=${DEPZ_EXPORTS_MAP}")
endif()
add_executable(unit_cross_image cross_image/cross_image_tests.cpp)
target_link_libraries(unit_cross_image PRIVATE depz_test_cross_image depz depz_internal depz_doctest depz_warnings)
add_test(NAME unit.cross_image COMMAND unit_cross_image)
set_tests_properties(unit.cross_image PROPERTIES LABELS unit TIMEOUT 60)

add_executable(unit_controls unit_controls.cpp)
target_link_libraries(unit_controls PRIVATE depz_controls depz_doctest depz_warnings)
add_test(NAME unit.controls COMMAND unit_controls)
set_tests_properties(unit.controls PROPERTIES LABELS unit TIMEOUT 60)

# Each library exports exactly the functions its header declares: nm on Linux, the
# export table (dumpbin, beside MSVC's link.exe) on Windows.
set(_depz_symbols_tool "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(_depz_symbols_tool -DNM=${CMAKE_NM})
elseif(MSVC)
  get_filename_component(_depz_linker_dir "${CMAKE_LINKER}" DIRECTORY)
  find_program(DEPZ_DUMPBIN dumpbin HINTS "${_depz_linker_dir}")
  if(DEPZ_DUMPBIN)
    set(_depz_symbols_tool -DDUMPBIN=${DEPZ_DUMPBIN})
  endif()
endif()
if(_depz_symbols_tool)
  foreach(lib depz depz_inference depz_depth)
    if(lib STREQUAL "depz")
      set(header depz.h)
    else()
      string(REPLACE "depz_" "" header ${lib})
      set(header ${header}.h)
    endif()
    # libdepz also exports the internal functions its internal header declares (exactly those):
    # depz_internal_image_ops, for the other module libraries (porting.md, question 8).
    set(internal "")
    if(lib STREQUAL "depz")
      set(internal -DINTERNAL_HEADER=${PROJECT_SOURCE_DIR}/src/common/image_ops.h)
    endif()
    add_test(NAME exports.${lib}
      COMMAND ${CMAKE_COMMAND} -DLIB=$<TARGET_FILE:${lib}> -DHEADER=${PROJECT_SOURCE_DIR}/include/depz/${header}
              ${internal} ${_depz_symbols_tool} -P ${CMAKE_CURRENT_SOURCE_DIR}/check_exports.cmake)
    set_tests_properties(exports.${lib} PROPERTIES LABELS abi)
    # depz_controls is linked into each of the three (DepzLibrary.cmake INTERNAL): hidden there
    add_test(NAME exports.${lib}.controls-hidden
      COMMAND ${CMAKE_COMMAND} -DLIB=$<TARGET_FILE:${lib}> -DNAMESPACE=depz::controls ${_depz_symbols_tool}
              -P ${CMAKE_CURRENT_SOURCE_DIR}/check_hidden_symbols.cmake)
    set_tests_properties(exports.${lib}.controls-hidden PROPERTIES LABELS abi)
  endforeach()
endif()

# c_api.md section 3: every function the headers export runs inside the exception guard
# (the list generated from include/depz/*.h, checked against src/; also in make test-fast).
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
  add_test(NAME abi.guarded COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_guarded.py ${PROJECT_SOURCE_DIR})
  set_tests_properties(abi.guarded PROPERTIES LABELS abi)
endif()

# The parity harness: the contract vectors against this library.
# It links the timing and geometry code itself (internal C++, not the C ABI) and,
# with the closed part, the closed part's runners (parity/parity.hpp).
add_executable(parity parity/parity.cpp parity/cache_dir.cpp parity/metrics.cpp parity/calibration_api.cpp parity/camera_listing.cpp parity/camera_models.cpp parity/camera_timing.cpp parity/classical_depth.cpp
  parity/controls.cpp parity/filters.cpp parity/filters_ceiling.cpp parity/postprocess.cpp parity/frame_block.cpp parity/frame_info.cpp parity/stage_failure.cpp parity/photo.cpp parity/pipeline_config.cpp parity/canvas.cpp parity/pipeline_corrections.cpp parity/lens_models.cpp
  parity/model_catalog.cpp parity/scale_fit.cpp parity/engine_slugs.cpp parity/recording.cpp parity/view_thumbnail.cpp parity/decode_gray.cpp parity/decode_nv12.cpp parity/jpeg_end.cpp parity/start_pictures.cpp
  parity/open_failures.cpp parity/usbfs.cpp)
target_link_libraries(parity PRIVATE depz_depth depz_capture depz_classical depz_controls depz_timing depz_doctest depz_json
  depz_miniz depz_warnings)
target_include_directories(parity PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/parity)
target_compile_options(parity PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-ffp-contract=off>)
# A sanitizer build is unoptimised, and most of recalibration's time there went into reading its 19 MB of vectors a
# character at a time (the JSON parser, not the SDK). The harness's own code gets -O1; the SDK's stays as it is,
# and both keep every check of the sanitizers. GCC 15 with -O1 and the sanitizers takes parts of its own <regex> for
# uninitialised (std::function in regex_automaton.h): that warning is off for these two, in this build only.
if("${CMAKE_CXX_FLAGS} ${CMAKE_SHARED_LINKER_FLAGS}" MATCHES "-fsanitize=" AND NOT MSVC)
  target_compile_options(parity PRIVATE -O1 $<$<CXX_COMPILER_ID:GNU>:-Wno-maybe-uninitialized>)
  if(DEPZ_WITH_PRIVATE AND TARGET depz_private_parity)
    target_compile_options(depz_private_parity PRIVATE -O1 $<$<CXX_COMPILER_ID:GNU>:-Wno-maybe-uninitialized>)
  endif()
endif()
if(DEPZ_WITH_PRIVATE AND TARGET depz_private_parity)
  target_link_libraries(parity PRIVATE depz_private_parity)
  target_compile_definitions(parity PRIVATE DEPZ_PARITY_CLOSED=1)
endif()
if(DEPZ_OPENCV_JPEG_SIMD_ON)
  set(_depz_jpeg_label jpeg-simd)
else()
  set(_depz_jpeg_label jpeg-no-simd)
endif()
# One ctest entry per family (parity.<family>: ctest -j runs them side by side, each with
# its own time), and parity.unit for the harness's other test cases, which also checks
# that this list names every family of parity/parity.cpp's families(). Each writes its part of
# the report into parity-reports/ of the build folder; tests/run_parity.py --reports prints the
# whole one from them after ctest (make test-native), without a second run of the vectors.
set(DEPZ_PARITY_FAMILIES errors calibration-storage lens-models camera-protocol camera-models camera-listing camera-family-modes camera-family-controls camera-resolve camera-lock-keys settings cache-dir metrics
  calibration-sdk-json calibration-api rectification view camera-timing point-time auto-exposure usbfs frame-block frame-info recording recording-live recalibration view-thumbnail decode-gray decode-nv12 jpeg-end start-pictures region error-cases conformance
  pipeline-description controls classical-depth model-support model-catalog engine-slugs engine-info runtime-version progress engine-placement engines-onnx-cpu engines-onnx-coreml engines-openvino engines-onnx-cuda engines-rknn-npu engines-litert-gpu
  engines-mnn engines-tensorrt engines-dynamic-output filters filters-ceiling postprocess scale-fit stage-failure photo pipeline-config canvas frame-calibration pipeline-corrections neural-depth neural-depth-onnx-cpu inference-controls pipeline-info recalibration-reset recalibration-stored-correction golden region-runtime data c-api not-ported)
string(REPLACE ";" "," _depz_parity_list "${DEPZ_PARITY_FAMILIES}")
set(_depz_parity_reports ${PROJECT_BINARY_DIR}/parity-reports)
file(MAKE_DIRECTORY ${_depz_parity_reports})
list(JOIN DEPZ_PARITY_FAMILIES "\n" _depz_parity_lines)
file(WRITE ${_depz_parity_reports}/families.txt "${_depz_parity_lines}\n")
add_test(NAME parity.unit COMMAND parity --contracts ${DEPZ_CONTRACTS_DIR} --expect-families ${_depz_parity_list}
  --report ${_depz_parity_reports}/unit.json "-tce=families,physical*")
# Alone, and longer than its longest wait (120 s): the recalibration controller's cases have upper
# limits on the clock.
set_tests_properties(parity.unit PROPERTIES LABELS "parity;${_depz_jpeg_label}" TIMEOUT 300 RUN_SERIAL TRUE)
# Recalibration on rendered places (closed: recal_physical_tests.cpp): about 25 s on 8 cores, a minute and a half of one.
if(DEPZ_WITH_PRIVATE AND TARGET depz_private_parity)
  add_test(NAME parity.recalibration-physical COMMAND parity --contracts ${DEPZ_CONTRACTS_DIR} "-tc=physical*")
  set_tests_properties(parity.recalibration-physical PROPERTIES LABELS "parity;slow" TIMEOUT 300 PROCESSORS 4)
endif()
# Compared by another program's test cases (run_family_elsewhere.cmake), where that program is built;
# elsewhere the harness's own entry says "compared elsewhere: skipped".
set(_depz_compared_by "")
function(_depz_family_compared_by family program count cases)
  add_test(NAME parity.${family} COMMAND ${CMAKE_COMMAND} -DPARITY=$<TARGET_FILE:parity> -DCONTRACTS=${DEPZ_CONTRACTS_DIR}
    -DFAMILY=${family} -DREPORT=${_depz_parity_reports}/family-${family}.json -DPROGRAM=$<TARGET_FILE:${program}>
    "-DCASES=${cases}" -DCOUNT=${count} -DBY=${program} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_family_elsewhere.cmake)
  set_tests_properties(parity.${family} PROPERTIES LABELS parity TIMEOUT 300
    ENVIRONMENT "DEPZ_CONTRACTS_DIR=${DEPZ_CONTRACTS_DIR}"
    SKIP_REGULAR_EXPRESSION "^contracts not found: skipped")
endfunction()
if(DEPZ_WITH_PRIVATE)
  _depz_family_compared_by(recalibration-reset abi_recalibration_hooks 1 "*(reset_vectors.json)*")
  _depz_family_compared_by(recalibration-stored-correction abi_recalibration_hooks 2 "*(stored_correction_vectors.json)*")
  # wall-clock waits, as abi.recalibration-hooks
  set_tests_properties(parity.recalibration-reset parity.recalibration-stored-correction PROPERTIES RUN_SERIAL TRUE)
  _depz_family_compared_by(engine-placement parity 1 "the placement guarantee's rules*")
  list(APPEND _depz_compared_by recalibration-reset recalibration-stored-correction engine-placement)
endif()
if(EXISTS "${DEPZ_CONTRACTS_DIR}/sdk/progress_vectors.json")  # unit_progress, above
  _depz_family_compared_by(progress unit_progress 1 "progress: the events and the printed text*")
  list(APPEND _depz_compared_by progress)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")  # unit_engines, below
  _depz_family_compared_by(runtime-version unit_engines 1 "EngineInfo.runtime_version is*")
  list(APPEND _depz_compared_by runtime-version)
endif()
foreach(family ${DEPZ_PARITY_FAMILIES})
  if(family IN_LIST _depz_compared_by)
    continue()
  endif()
  add_test(NAME parity.${family} COMMAND parity --contracts ${DEPZ_CONTRACTS_DIR} --family ${family}
    --report ${_depz_parity_reports}/family-${family}.json -tc=families)
  set_tests_properties(parity.${family} PROPERTIES LABELS "parity;${_depz_jpeg_label}" TIMEOUT 120 SKIP_RETURN_CODE 77)
endforeach()
# A sanitizer build (make test-native-san) runs model-support several times slower: measured
# 44-100 s under ASan+UBSan with ctest -j on a loaded runner, and once over 120 s. Only there
# it gets more time; the test and its assertions are the same.
# recalibration: its model_geometry vectors (f/recal-first-apply) prepare 15 canvases, the
# remap tables included, up to 1280x720 for the fisheye models: 18 of its 53 s under
# ASan+UBSan on a pod alone, 62.5 s at -j4 on 4 cores, over 120 s on the 4-core hosted runner
# (plain build 3.1 s, its recalibration step as fast as before). calibration-api and
# rectification: 102.9 s and 72.2 s on the hosted runner (41 s and 33 s at -j4 on a pod's
# 4 cores), about 2x that. The plain build's limits are the same.
if("${CMAKE_CXX_FLAGS} ${CMAKE_SHARED_LINKER_FLAGS}" MATCHES "-fsanitize=")
  set_tests_properties(parity.model-support parity.recalibration PROPERTIES TIMEOUT 300)
  set_tests_properties(parity.calibration-api PROPERTIES TIMEOUT 210)
  set_tests_properties(parity.rectification PROPERTIES TIMEOUT 150)
  # Computing, not waits, decides how long these run (ASan + UBSan, alone): unit.pipeline_in_flight 86 s on
  # x86-64 and 142 s on ARM, parity.view 54 s, unit.decode-strips 16 s and unit.usb-stream 20 s; on a runner
  # at several times its cores the first three were over the plain limits (2026-12-30).
  set_tests_properties(unit.pipeline_in_flight PROPERTIES TIMEOUT 600)
  set_tests_properties(parity.view PROPERTIES TIMEOUT 400)
  set_tests_properties(unit.decode-strips PROPERTIES TIMEOUT 180)
  if(TEST unit.usb-stream)
    set_tests_properties(unit.usb-stream PROPERTIES TIMEOUT 300)
  endif()
endif()
# The GPU engine families build their TensorRT engines and CUDA sessions on the host's one GPU:
# engines-tensorrt takes 38-90 s alone on an RTX 3090 and 53-59 s on an RTX 4000 Ada (2026-12-06),
# and passed 120 s every time on a 16-core pod whose CPUs other jobs kept busy, beside
# engines-onnx-cuda (ctest -j). Only they get more time; where the packs are not given
# (DEPZ_TEST_CUDA_WHEELS / DEPZ_TEST_TRT_WHEELS) they skip in seconds as before.
set_tests_properties(parity.engines-tensorrt parity.engines-onnx-cuda PROPERTIES TIMEOUT 300)
# golden's neural cases: they download the catalog's model and the cpu pack's pinned ONNX Runtime
# (label network: ctest -LE network leaves it out where there is none)
add_test(NAME parity.golden-network COMMAND parity --contracts ${DEPZ_CONTRACTS_DIR} --family golden -tc=families)
set_tests_properties(parity.golden-network PROPERTIES LABELS "parity;network;${_depz_jpeg_label}" TIMEOUT 900 SKIP_RETURN_CODE 77 PROCESSORS 4
  ENVIRONMENT "DEPZ_PARITY_NETWORK=1")

# The OpenCV linked is the one asked for, the JPEG decoder's SIMD included.
add_executable(unit_opencv unit_opencv.cpp)
target_link_libraries(unit_opencv PRIVATE depz_opencv depz_doctest depz_warnings)
target_compile_definitions(unit_opencv PRIVATE DEPZ_JPEG_SIMD=$<BOOL:${DEPZ_OPENCV_JPEG_SIMD_ON}>)
add_test(NAME unit.opencv COMMAND unit_opencv)
set_tests_properties(unit.opencv PROPERTIES LABELS "unit;${_depz_jpeg_label}" TIMEOUT 30)

# When the loader loads the app-local VC++ runtime's companions (Windows; the rule on every system).
add_executable(unit_engines_vc_companions unit_vc_companions.cpp)
target_link_libraries(unit_engines_vc_companions PRIVATE depz_internal depz_json depz_doctest depz_warnings)
add_test(NAME unit.engines_vc_companions COMMAND unit_engines_vc_companions)
set_tests_properties(unit.engines_vc_companions PROPERTIES LABELS unit TIMEOUT 60)

# The loader's PATH rule for a preloaded library's siblings (Windows; nothing elsewhere): every system.
add_executable(unit_engines_dll_path unit_dll_path.cpp)
target_link_libraries(unit_engines_dll_path PRIVATE depz_internal depz_doctest depz_warnings)
add_test(NAME unit.engines_dll_path COMMAND unit_engines_dll_path)
set_tests_properties(unit.engines_dll_path PROPERTIES LABELS unit TIMEOUT 60)

# The loader's Windows error text when the Visual C++ runtime is missing or old: every system.
add_executable(unit_engines_vc_runtime unit_vc_runtime.cpp)
target_link_libraries(unit_engines_vc_runtime PRIVATE depz_internal depz_doctest depz_warnings)
add_test(NAME unit.engines_vc_runtime COMMAND unit_engines_vc_runtime)
set_tests_properties(unit.engines_vc_runtime PROPERTIES LABELS unit TIMEOUT 60)

# ---- the engines: the loader, the fetcher, the HTTP stack (tests/unit_engines.cpp) ----
# Not on Windows yet: the stand-ins are ELF libraries (a version definition through a GNU
# ld version script, sonames), and the tests read /proc/self/maps and fork + exec
# (porting.md, "N-win: MSVC"). The Windows engine tests come with PE stand-ins.
if(NOT WIN32)
# Stand-ins: vendor runtimes named like ONNX Runtime's with an ELF version definition, and
# engine plugins of this ABI and SDK version, of another ABI, of another SDK version.
set(DEPZ_FAKE_DIR "${CMAKE_CURRENT_BINARY_DIR}/fake")
foreach(v 1.2.3 1.3.0 1.0.0)
  string(REPLACE "." "_" id ${v})
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/fake_runtime_${id}.map"
       "VERS_${v} { global: fake_runtime_version; fake_runtime_version_${id}; local: *; };\n")
  add_library(fake_runtime_${id} SHARED engines/fake_runtime.c)
  # the version in a symbol's name too, as TensorRT's tensorrt_version_10_16_1_11
  target_compile_definitions(fake_runtime_${id} PRIVATE FAKE_RUNTIME_VERSION="${v}"
                                                        FAKE_VERSION_SYMBOL=fake_runtime_version_${id})
  set_target_properties(fake_runtime_${id} PROPERTIES OUTPUT_NAME onnxruntime VERSION ${v} SOVERSION 1
    LIBRARY_OUTPUT_DIRECTORY "${DEPZ_FAKE_DIR}/runtime-${v}" C_VISIBILITY_PRESET hidden)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")  # an ELF version definition: GNU ld / lld only
    target_link_options(fake_runtime_${id} PRIVATE "LINKER:--version-script=${CMAKE_CURRENT_BINARY_DIR}/fake_runtime_${id}.map")
  endif()
endforeach()
# librknnrt stand-ins: the version only in the file's bytes (no ELF version definition).
foreach(v 2.5.0 2.4.0)
  string(REPLACE "." "_" id ${v})
  add_library(fake_rknnrt_${id} SHARED engines/fake_rknnrt.c)
  target_compile_definitions(fake_rknnrt_${id} PRIVATE FAKE_RUNTIME_VERSION="${v}")
  set_target_properties(fake_rknnrt_${id} PROPERTIES OUTPUT_NAME rknnrt
    LIBRARY_OUTPUT_DIRECTORY "${DEPZ_FAKE_DIR}/rknnrt-${v}" C_VISIBILITY_PRESET hidden)
endforeach()
# The fake plugin under the rknn engine kind's name.
add_library(fake_plugin_rknn MODULE engines/fake_plugin.cpp)
target_compile_definitions(fake_plugin_rknn PRIVATE DEPZ_BUILDING_ENGINE_PLUGIN FAKE_SDK="${DEPZ_VERSION}")
target_link_libraries(fake_plugin_rknn PRIVATE depz depz_internal ${CMAKE_DL_LIBS})
set_target_properties(fake_plugin_rknn PROPERTIES OUTPUT_NAME depz_engine_rknn
  PREFIX "${DEPZ_ENGINE_PLUGIN_PREFIX}" SUFFIX "${DEPZ_ENGINE_PLUGIN_SUFFIX}"
  LIBRARY_OUTPUT_DIRECTORY "${DEPZ_FAKE_DIR}/plugins-rknn" CXX_VISIBILITY_PRESET hidden)
# old_abi: a plugin of a 0.3 engine pack (ABI 1, its take_warning), of this SDK's version string
foreach(variant good bad_abi bad_sdk old_abi)
  add_library(fake_plugin_${variant} MODULE engines/fake_plugin.cpp)
  set(defs)
  set(sdk "${DEPZ_VERSION}")   # the SDK version the libraries are built with (0.3.0rc1, not PROJECT_VERSION's 0.3.0)
  if(variant STREQUAL "bad_abi")
    set(defs FAKE_ABI=99)
  elseif(variant STREQUAL "old_abi")
    set(defs FAKE_ABI=1 FAKE_OLD)
  elseif(variant STREQUAL "bad_sdk")
    set(sdk "0.0.0-other")
  endif()
  target_compile_definitions(fake_plugin_${variant} PRIVATE DEPZ_BUILDING_ENGINE_PLUGIN ${defs} FAKE_SDK="${sdk}")
  target_link_libraries(fake_plugin_${variant} PRIVATE depz depz_internal ${CMAKE_DL_LIBS})
  set_target_properties(fake_plugin_${variant} PROPERTIES OUTPUT_NAME depz_engine_onnx
  PREFIX "${DEPZ_ENGINE_PLUGIN_PREFIX}" SUFFIX "${DEPZ_ENGINE_PLUGIN_SUFFIX}"
    LIBRARY_OUTPUT_DIRECTORY "${DEPZ_FAKE_DIR}/plugins-${variant}" CXX_VISIBILITY_PRESET hidden)
endforeach()

# A plugin linked to its runtime (as the mnn plugin is to libMNN): DT_NEEDED libonnxruntime.so.1,
# no RPATH - it loads only once the loader has preloaded the component's runtime.
add_library(fake_plugin_linked MODULE engines/fake_plugin.cpp)
target_compile_definitions(fake_plugin_linked PRIVATE DEPZ_BUILDING_ENGINE_PLUGIN FAKE_SDK="${DEPZ_VERSION}"
                                                      FAKE_LINKED)
target_link_libraries(fake_plugin_linked PRIVATE depz depz_internal fake_runtime_1_2_3 ${CMAKE_DL_LIBS})
set_target_properties(fake_plugin_linked PROPERTIES OUTPUT_NAME depz_engine_onnx
  PREFIX "${DEPZ_ENGINE_PLUGIN_PREFIX}" SUFFIX "${DEPZ_ENGINE_PLUGIN_SUFFIX}"
  LIBRARY_OUTPUT_DIRECTORY "${DEPZ_FAKE_DIR}/plugins-linked" CXX_VISIBILITY_PRESET hidden SKIP_BUILD_RPATH ON)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(unit_engines unit_engines.cpp)
  target_link_libraries(unit_engines PRIVATE depz_engines_core depz depz_doctest depz_json depz_warnings)
  target_include_directories(unit_engines PRIVATE "${miniz_SOURCE_DIR}")
  target_compile_definitions(unit_engines PRIVATE
    DEPZ_FAKE_DIR="${DEPZ_FAKE_DIR}"
    DEPZ_SDK_VERSION="${DEPZ_VERSION}"
    MINIZ_NO_ZLIB_COMPATIBLE_NAMES MINIZ_NO_ARCHIVE_WRITING_APIS MINIZ_NO_TIME)
  # contracts/engines/runtime_version_vectors.json, when contracts/ is there (not in the public
  # mirror's tree: contracts/ is not published)
  if(EXISTS "${DEPZ_CONTRACTS_DIR}/engines/runtime_version_vectors.json")
    target_compile_definitions(unit_engines PRIVATE DEPZ_CONTRACTS_DIR="${DEPZ_CONTRACTS_DIR}")
  endif()
  add_dependencies(unit_engines fake_runtime_1_2_3 fake_runtime_1_3_0 fake_runtime_1_0_0
                   fake_plugin_good fake_plugin_bad_abi fake_plugin_bad_sdk fake_plugin_old_abi
                   fake_rknnrt_2_5_0 fake_rknnrt_2_4_0 fake_plugin_rknn fake_plugin_linked)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME unit.engines COMMAND unit_engines)
  set_tests_properties(unit.engines PROPERTIES LABELS unit TIMEOUT 120)
else()
  # Not built, not run: the suite and its stand-ins are Linux ones - runtimes with ELF
  # version definitions, .so names, linux rows with glibc_min, /proc/self/maps, <link.h>
  # - and a non-ELF system (macOS) has no stand-ins of its own yet (porting.md, macOS capture).
  add_test(NAME unit.engines COMMAND ${CMAKE_COMMAND} -E echo
           "SKIPPED: unit.engines needs the Linux (ELF) stand-in runtimes; none for ${CMAKE_SYSTEM_NAME} yet")
  set_tests_properties(unit.engines PROPERTIES LABELS unit SKIP_REGULAR_EXPRESSION "SKIPPED:")
endif()

# The engines through the public C API (libdepz_inference): describe_engines with no
# pack, a program's engine with no pack, the real onnx-cpu (with the closed part:
# the onnx plugin, the cpu pack installed from the pinned wheel, engine-level parity).
add_executable(engines_api_tests engines_api_tests.cpp)
target_link_libraries(engines_api_tests PRIVATE depz_inference depz_doctest depz_json depz_warnings)
target_compile_definitions(engines_api_tests PRIVATE
  DEPZ_WHEEL_DIR="${DEPZ_ENGINE_WHEEL_DIR}"
  DEPZ_CONTRACTS="${DEPZ_CONTRACTS_DIR}"
  DEPZ_TEST_WITH_PRIVATE=$<BOOL:${DEPZ_WITH_PRIVATE}>
  DEPZ_TEST_WITH_MNN=$<TARGET_EXISTS:depz_engine_mnn>
  DEPZ_MNN_TEST_LIBRARY="${DEPZ_MNN_LIBRARY}"
  DEPZ_BUILT_FAKE_PLUGIN="$<TARGET_FILE_NAME:fake_plugin_good>"
  DEPZ_BUILT_ONNX_PLUGIN="$<$<TARGET_EXISTS:depz_engine_onnx>:$<TARGET_FILE_NAME:depz_engine_onnx>>"
)
target_include_directories(engines_api_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/src)
foreach(plugin depz_engine_onnx depz_engine_openvino depz_engine_rknn depz_engine_litert depz_engine_mnn depz_engine_tensorrt depz_engine_tensorrt11)
  if(TARGET ${plugin})
    add_dependencies(engines_api_tests ${plugin})
  endif()
endforeach()
add_test(NAME engines.api COMMAND engines_api_tests)
set_tests_properties(engines.api PROPERTIES LABELS unit TIMEOUT 300)

# Preparing a model ahead (depz_prepare_model) through the public C API.
add_executable(setup_api_tests setup_api_tests.cpp)
target_link_libraries(setup_api_tests PRIVATE depz_inference depz_doctest depz_json depz_warnings)
target_compile_definitions(setup_api_tests PRIVATE DEPZ_WHEEL_DIR="${DEPZ_ENGINE_WHEEL_DIR}"
                           DEPZ_TEST_WITH_PRIVATE=$<BOOL:${DEPZ_WITH_PRIVATE}>)
if(TARGET depz_engine_onnx)
  add_dependencies(setup_api_tests depz_engine_onnx)
endif()
add_test(NAME setup.api COMMAND setup_api_tests)
set_tests_properties(setup.api PROPERTIES LABELS unit TIMEOUT 120)
endif()

# Where a CUDA line's libraries are looked for and the reason when they are not (engines/cuda_search.hpp;
# Windows: the loader's library_file in PATH's absolute folders, F-win-26): every system.
add_executable(unit_engines_cuda_search unit_cuda_search.cpp)
target_link_libraries(unit_engines_cuda_search PRIVATE depz_engines_core depz depz_doctest depz_json depz_warnings)
add_test(NAME unit.engines_cuda_search COMMAND unit_engines_cuda_search)
set_tests_properties(unit.engines_cuda_search PROPERTIES LABELS unit TIMEOUT 60)

# An engine plugin exports exactly its plugin interface (cmake/depz_engine_plugin.map).
foreach(plugin depz_engine_onnx depz_engine_openvino depz_engine_rknn depz_engine_litert depz_engine_mnn depz_engine_tensorrt depz_engine_tensorrt11)
  if(_depz_symbols_tool AND TARGET ${plugin})
    add_test(NAME exports.${plugin}
      COMMAND ${CMAKE_COMMAND} -DLIB=$<TARGET_FILE:${plugin}> ${_depz_symbols_tool}
              -P ${CMAKE_CURRENT_SOURCE_DIR}/check_plugin_exports.cmake)
    set_tests_properties(exports.${plugin} PROPERTIES LABELS abi)
  endif()
endforeach()
# The vendored vendor headers are the ones their READMEs pin (sha256).
if(DEPZ_WITH_PRIVATE)
  add_test(NAME unit.vendored
    COMMAND ${CMAKE_COMMAND} -DDIR=${DEPZ_PRIVATE_DIR}/third_party/onnxruntime-1.26.0
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_vendored.cmake)
  set_tests_properties(unit.vendored PROPERTIES LABELS unit)
  add_test(NAME unit.vendored_openvino
    COMMAND ${CMAKE_COMMAND} -DDIR=${DEPZ_PRIVATE_DIR}/third_party/openvino-2026.2.1
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_vendored.cmake)
  set_tests_properties(unit.vendored_openvino PROPERTIES LABELS unit)
  add_test(NAME unit.vendored_tensorrt
    COMMAND ${CMAKE_COMMAND} -DDIR=${DEPZ_PRIVATE_DIR}/third_party/tensorrt-10.8.0
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_vendored.cmake)
  set_tests_properties(unit.vendored_tensorrt PROPERTIES LABELS unit)
  add_test(NAME unit.vendored_tensorrt11
    COMMAND ${CMAKE_COMMAND} -DDIR=${DEPZ_PRIVATE_DIR}/third_party/tensorrt-11.4.0
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_vendored.cmake)
  set_tests_properties(unit.vendored_tensorrt11 PROPERTIES LABELS unit)
endif()

# The installed SDK as a program of your own uses it (tests/check_installed.cmake): this
# build installed into a folder with a space in its name (and, but on Windows, non-ASCII
# letters), the examples built against it through find_package(depz), their Makefile and
# pkg-config, and run. Not in a sanitizer build (make
# test-native-san): the programs it builds against the install are plain ones, and a library
# built with -fsanitize=address loads only behind the ASan runtime ("ASan runtime does not come
# first"); the shipped archive is never a sanitizer build.
if(DEPZ_BUILD_EXAMPLES AND NOT "${CMAKE_CXX_FLAGS} ${CMAKE_SHARED_LINKER_FLAGS}" MATCHES "-fsanitize=")
  # Not on Windows: non-ASCII letters there are F-win-01's (a path outside the ANSI code page).
  if(WIN32)
    set(installed_prefix "${CMAKE_BINARY_DIR}/dist test/prefix")
  else()
    set(installed_prefix "${CMAKE_BINARY_DIR}/dépz sdk/Тест")
  endif()
  # The third-party folders the install takes libraries and licence files from (absolute paths
  # of the machine that built: the shared native-deps cache); "|"-joined, a ctest argument.
  set(_depz_build_deps "${OpenCV_DIR}")
  if(_depz_mnn_prefix)
    list(APPEND _depz_build_deps "${_depz_mnn_prefix}")
  endif()
  string(REPLACE ";" "|" _depz_build_deps "${_depz_build_deps}")
  add_test(NAME dist.installed
    COMMAND ${CMAKE_COMMAND} -DINSTALL_FROM=${CMAKE_BINARY_DIR} "-DPREFIX=${installed_prefix}"
            "-DBUILD_DEPS=${_depz_build_deps}"
            -DWORK=${CMAKE_BINARY_DIR}/dist-test-work -DCLOSED=${DEPZ_WITH_PRIVATE} -DLIBDIR=${CMAKE_INSTALL_LIBDIR}
            -DRECORDING=${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv "-DGENERATOR=${CMAKE_GENERATOR}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_installed.cmake)
  set_tests_properties(dist.installed PROPERTIES LABELS dist TIMEOUT 600 RUN_SERIAL TRUE
    SKIP_REGULAR_EXPRESSION "DEPZ_SKIP: ")
endif()

# The command line's version: depz --version, depz version, and the usage's exit 2.
add_test(NAME cli.version
  COMMAND ${CMAKE_COMMAND} -DDEPZ=$<TARGET_FILE:depz_cli> "-DVERSION=${DEPZ_VERSION}"
          -P ${CMAKE_CURRENT_SOURCE_DIR}/check_cli_version.cmake)
set_tests_properties(cli.version PROPERTIES LABELS cli TIMEOUT 60)
add_test(NAME cli.camera
  COMMAND ${CMAKE_COMMAND} -DDEPZ_CAMERA=$<TARGET_FILE:depz_camera_cli> "-DVERSION=${DEPZ_VERSION}"
          -DWORK=${CMAKE_BINARY_DIR}/cli-camera-work -P ${CMAKE_CURRENT_SOURCE_DIR}/check_camera_command.cmake)
set_tests_properties(cli.camera PROPERTIES LABELS cli TIMEOUT 60)
# The same program where a person meets it: a full disk, a folder that is not theirs, Ctrl+C in a terminal.
find_program(DEPZ_TEST_PYTHON3 python3)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND DEPZ_TEST_PYTHON3)
  set(_depz_camera_trials not_writable interrupt_check)
  if(EXISTS "${DEPZ_CONTRACTS_DIR}/models/engines.json")  # the engine pack they load: its name and size
    list(APPEND _depz_camera_trials full_disk cancel_prepare)
  endif()
  foreach(case IN LISTS _depz_camera_trials)
    add_test(NAME cli.camera.${case}
      COMMAND ${DEPZ_TEST_PYTHON3} -I ${CMAKE_CURRENT_SOURCE_DIR}/camera_command_trials.py ${case}
              $<TARGET_FILE:depz_camera_cli> $<TARGET_FILE:unit_http_local> ${DEPZ_CONTRACTS_DIR}/models/engines.json)
    set_tests_properties(cli.camera.${case} PROPERTIES LABELS cli TIMEOUT 120 SKIP_RETURN_CODE 77)
  endforeach()
endif()

# Every test program links the threads library (Threads::Threads, found at the top). Before glibc
# 2.34 pthread is libpthread, not libc: a program whose own code starts a std::thread (most of
# these: the ABI tests' sources, callbacks and pumps; the HTTP test server) does not link without
# it there - the manylinux_2_28 release toolchain and any older-glibc system (abi_recalibration
# was the one that failed first). The libraries' own Threads link is PRIVATE and does not reach a
# program; one rule here instead of one per target, so a new test cannot miss it.
function(_depz_tests_link_threads dir)
  get_property(_targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
  foreach(_t IN LISTS _targets)
    get_target_property(_type ${_t} TYPE)
    if(_type STREQUAL "EXECUTABLE")
      target_link_libraries(${_t} PRIVATE Threads::Threads)
    endif()
  endforeach()
  get_property(_subs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
  foreach(_sub IN LISTS _subs)
    _depz_tests_link_threads("${_sub}")
  endforeach()
endfunction()
_depz_tests_link_threads("${CMAKE_CURRENT_SOURCE_DIR}")
