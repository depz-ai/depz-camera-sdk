# SPDX-License-Identifier: Apache-2.0
#
# The examples: one per extension point, built and run by ctest (label
# "example"), and the contract's end-to-end example when contracts/ is there.
function(depz_example name source)
  add_executable(${name} ${source})
  target_link_libraries(${name} PRIVATE ${ARGN} depz_warnings)
  if(DEPZ_BUILD_TESTS)
    add_test(NAME example.${name} COMMAND ${name})
    set_tests_properties(example.${name} PROPERTIES LABELS example TIMEOUT 30)
  endif()
endfunction()

depz_example(custom_source custom_source.c depz)
depz_example(custom_stage custom_stage.cpp depz)
depz_example(custom_stage_c custom_stage.c depz)
depz_example(custom_engine custom_engine.c depz_inference)
depz_example(custom_model custom_model.cpp depz_depth)
# The scan resolves every attached camera; with the closed part that reads each one's
# flash (requests to the camera): a test of the open build only (tests/hardware_gate.cmake).
add_executable(list_cameras list_cameras.c)
target_link_libraries(list_cameras PRIVATE depz depz_warnings)
add_executable(list_cameras_cpp list_cameras.cpp)
target_link_libraries(list_cameras_cpp PRIVATE depz depz_warnings)
if(DEPZ_BUILD_TESTS AND NOT DEPZ_WITH_PRIVATE)
  # Without a camera: the list is empty and the program still succeeds.
  add_test(NAME example.list_cameras COMMAND list_cameras)
  add_test(NAME example.list_cameras_cpp COMMAND list_cameras_cpp)
  set_tests_properties(example.list_cameras example.list_cameras_cpp PROPERTIES LABELS example TIMEOUT 30
    PASS_REGULAR_EXPRESSION "[0-9]+ camera\\(s\\)")
endif()

# The depth examples run a catalog model through the depth stage on a recording: that needs
# depz_inference_create (N6b) and the stage's rectified canvas at the model's input size
# (N6c; porting.md). Their tests are on from then (one switch, also the installed-SDK check's).
option(DEPZ_EXAMPLE_DEPTH_TESTS "Run the depth_to_disk examples in the tests (needs N6b + N6c)" OFF)

# Depth to disk: on the contract's tiny recording (the classical matcher sgbm; the
# recording's calibration gives depth, else the disparity is written).
foreach(lang c cpp)
  if(lang STREQUAL "c")
    set(_name depth_to_disk)
  else()
    set(_name depth_to_disk_cpp)
  endif()
  add_executable(${_name} depth_to_disk.${lang})
  target_link_libraries(${_name} PRIVATE depz_depth depz_warnings)
  if(DEPZ_BUILD_TESTS AND DEPZ_WITH_PRIVATE AND DEPZ_EXAMPLE_DEPTH_TESTS AND EXISTS "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv")
    set(_out "${CMAKE_CURRENT_BINARY_DIR}/${_name}_out")
    add_test(NAME example.${_name}
      COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:${_name}> -DOUT=${_out}
              -DRECORDING=${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv
              -P ${CMAKE_CURRENT_SOURCE_DIR}/check_depth_to_disk.cmake)
    set_tests_properties(example.${_name} PROPERTIES LABELS example TIMEOUT 60)
  endif()
  # No model on a recording of one eye (an Odin's): the catalog's mono model, never the stereo
  # default (model_needs_stereo: field test of 0.3.4). The model is downloaded on first use and
  # runs on onnx-cpu (label network; skipped where the cpu pack is not installed or the model cannot be downloaded).
  if(DEPZ_BUILD_TESTS AND DEPZ_WITH_PRIVATE AND EXISTS "${DEPZ_CONTRACTS_DIR}/recording/tiny_mono.mkv")
    set(_out "${CMAKE_CURRENT_BINARY_DIR}/${_name}_mono_out")
    add_test(NAME example.${_name}.mono
      COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:${_name}> -DOUT=${_out}
              -DRECORDING=${DEPZ_CONTRACTS_DIR}/recording/tiny_mono.mkv -DFRAMES=1 -DENGINE=onnx-cpu
              -DMONO_CATALOG=${DEPZ_CONTRACTS_DIR}/models/catalog.json
              -P ${CMAKE_CURRENT_SOURCE_DIR}/check_depth_to_disk.cmake)
    set_tests_properties(example.${_name}.mono PROPERTIES LABELS "example;network" TIMEOUT 300
      SKIP_REGULAR_EXPRESSION "engine pack not installed;download_failed")
  endif()
endforeach()

# A recording replayed and recorded again: on the contract's tiny recording.
add_executable(replay_record replay_record.cpp)
target_link_libraries(replay_record PRIVATE depz depz_warnings)
if(DEPZ_BUILD_TESTS AND EXISTS "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv")
  add_test(NAME example.replay_record
    COMMAND replay_record "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv" "${CMAKE_CURRENT_BINARY_DIR}/replay_record_copy.mkv")
  set_tests_properties(example.replay_record PROPERTIES LABELS example TIMEOUT 30)
endif()
# The examples take the DEPZ_* settings from the environment (depz_config_from_env; a NULL
# config ignores it): DEPZ_RECALIBRATION reaches the pipeline's recalibration, whose mode in
# force replay_record prints (the closed part's). No site is reached: the web and the
# correction store off, the HTTP client held to this machine.
if(DEPZ_BUILD_TESTS AND DEPZ_WITH_PRIVATE AND EXISTS "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv")
  foreach(mode off continuous)
    add_test(NAME example.replay_record_env_${mode}
      COMMAND replay_record "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv"
              "${CMAKE_CURRENT_BINARY_DIR}/replay_record_env_${mode}.mkv")
    set_tests_properties(example.replay_record_env_${mode} PROPERTIES LABELS example TIMEOUT 60
      ENVIRONMENT "DEPZ_RECALIBRATION=${mode};DEPZ_CALIBRATION_API=off;DEPZ_CORRECTION_STORE=off;DEPZ_TEST_LOOPBACK_ONLY=1"
      PASS_REGULAR_EXPRESSION "recalibration ${mode}\n(.|\n)*replayed [1-9][0-9]* frames; the copy holds [1-9]")
  endforeach()
  # a mode the settings do not know: the example stops at its settings, as Python's import does
  add_test(NAME example.replay_record_env_bad
    COMMAND replay_record "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv"
            "${CMAKE_CURRENT_BINARY_DIR}/replay_record_env_bad.mkv")
  set_tests_properties(example.replay_record_env_bad PROPERTIES LABELS example TIMEOUT 30
    ENVIRONMENT "DEPZ_RECALIBRATION=sometimes;DEPZ_CALIBRATION_API=off;DEPZ_CORRECTION_STORE=off;DEPZ_TEST_LOOPBACK_ONLY=1"
    PASS_REGULAR_EXPRESSION "failed: invalid_argument \\(DEPZ_RECALIBRATION")
  # without the variable a recording's default holds: off
  add_test(NAME example.replay_record_env_unset
    COMMAND ${CMAKE_COMMAND} -E env --unset=DEPZ_RECALIBRATION DEPZ_CALIBRATION_API=off DEPZ_CORRECTION_STORE=off
            DEPZ_TEST_LOOPBACK_ONLY=1 $<TARGET_FILE:replay_record> "${DEPZ_CONTRACTS_DIR}/recording/tiny_stereo.mkv"
            "${CMAKE_CURRENT_BINARY_DIR}/replay_record_env_unset.mkv")
  set_tests_properties(example.replay_record_env_unset PROPERTIES LABELS example TIMEOUT 60
    PASS_REGULAR_EXPRESSION "recalibration off\n(.|\n)*replayed [1-9][0-9]* frames; the copy holds [1-9]")
endif()

# contracts/sdk/examples/depth_frames.c: the C form of the reference's
# end-to-end example. It compiles against the headers and runs until the
# first call that is not there yet in this build (no camera found, not
# implemented, or a closed part this build does not have). It scans the
# attached cameras: without the closed part that reads sysfs only; with it,
# each DEPZ camera's flash record too (requests to the camera), so it is a test
# of the open build only (tests/hardware_gate.cmake checks it).
set(DEPZ_CONTRACT_EXAMPLE "${DEPZ_CONTRACTS_DIR}/sdk/examples/depth_frames.c")
if(EXISTS "${DEPZ_CONTRACT_EXAMPLE}")
  add_executable(depth_frames "${DEPZ_CONTRACT_EXAMPLE}")
  target_link_libraries(depth_frames PRIVATE depz_depth depz_warnings)
  if(DEPZ_BUILD_TESTS AND NOT DEPZ_WITH_PRIVATE)
    add_test(NAME example.depth_frames COMMAND depth_frames)
    set_tests_properties(example.depth_frames PROPERTIES LABELS example TIMEOUT 30
      PASS_REGULAR_EXPRESSION "(scan|find|support): [a-z_]+ ")
  endif()
endif()
