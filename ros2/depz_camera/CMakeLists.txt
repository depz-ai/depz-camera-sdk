# The DEPZ camera plugin for ROS 2: one node = one camera, on the SDK's public API (find_package(depz)) alone.
#   source /opt/ros/humble/setup.bash
#   cmake -S . -B build -Ddepz_DIR=<the SDK archive, unpacked>/lib/cmake/depz
#   cmake --build build
cmake_minimum_required(VERSION 3.16)
project(depz_camera CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# The .deb (packaging/build_deb.sh): the SDK's libraries are copied into lib/depz_camera_sdk/lib beside the component and found
# by a relative RUNPATH, and no path of the machine that built it stays in a binary (rcutils' log macros put __FILE__ into every node).
option(DEPZ_PACKAGE "build for the .deb: relative RUNPATH, the sources' folder not in the binaries" OFF)
if(DEPZ_PACKAGE)
  add_compile_options(-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=depz_camera)
endif()

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(diagnostic_msgs REQUIRED)
find_package(rclcpp_components REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(message_filters REQUIRED)
find_package(image_transport REQUIRED)
find_package(nav_msgs REQUIRED)
find_package(rosbag2_interfaces REQUIRED)
find_package(std_srvs REQUIRED)
find_package(tf2 REQUIRED)
find_package(tf2_ros REQUIRED)
find_package(depz REQUIRED CONFIG)

# The warnings of the SDK's own code (packages/depz-camera-sdk-native), on this package's targets, and errors when asked: the
# build of a user's compiler may warn about more.
option(DEPZ_CAMERA_WERROR "Treat warnings in the plugin's own code as errors" OFF)
set(_depz_warn -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
if(DEPZ_CAMERA_WERROR)
  list(APPEND _depz_warn -Werror)
endif()

# SLAM (README, Path and map): the driver takes the declarations of the SDK's depz/slam.h and finds the library itself when a
# node runs with slam:=true. An SDK without the header makes the same driver without it.
set(DEPZ_SLAM_INCLUDE_DIR "" CACHE PATH "the folder with depz/slam.h (empty: the SDK's)")
get_target_property(_depz_include depz::depz INTERFACE_INCLUDE_DIRECTORIES)
find_path(DEPZ_SLAM_HEADER depz/slam.h PATHS ${DEPZ_SLAM_INCLUDE_DIR} ${_depz_include} NO_DEFAULT_PATH)
if(DEPZ_SLAM_INCLUDE_DIR AND NOT EXISTS "${DEPZ_SLAM_INCLUDE_DIR}/depz/slam.h")
  message(FATAL_ERROR "DEPZ_SLAM_INCLUDE_DIR: no depz/slam.h in ${DEPZ_SLAM_INCLUDE_DIR}")
endif()
if(DEPZ_SLAM_HEADER)
  set(DEPZ_SLAM_SOURCES src/slam.cpp src/slam_library.cpp)
else()
  set(DEPZ_SLAM_SOURCES src/slam_none.cpp)
  message(STATUS "no depz/slam.h in the SDK: the driver is built without slam:=true")
endif()

# The node is a component (a container loads it, intra-process: no copies) and a program of its own.
add_library(depz_camera_component SHARED
  src/calibration_file.cpp
  src/camera_node.cpp
  src/capture_mode.cpp
  src/depth_model.cpp
  src/exposure_parameters.cpp
  src/frame_publisher.cpp
  src/messages.cpp
  src/node_config.cpp
  src/preparing.cpp
  src/recording_services.cpp
  src/ros_input.cpp
  src/slam_pace.cpp
  src/slam_walk_log.cpp
  src/stream_report.cpp
  src/supervisor.cpp
  ${DEPZ_SLAM_SOURCES}
)
target_compile_options(depz_camera_component PRIVATE ${_depz_warn})
target_link_libraries(depz_camera_component depz::depz depz::depz_inference depz::depz_depth ${CMAKE_DL_LIBS})
if(DEPZ_SLAM_HEADER)
  target_include_directories(depz_camera_component PRIVATE ${DEPZ_SLAM_HEADER})
endif()
ament_target_dependencies(depz_camera_component
  rclcpp rclcpp_components sensor_msgs geometry_msgs tf2 tf2_ros message_filters diagnostic_msgs
  image_transport nav_msgs rosbag2_interfaces std_srvs)
rclcpp_components_register_nodes(depz_camera_component "depz_ros2::CameraNode")

add_executable(camera_node src/main.cpp)
target_link_libraries(camera_node depz_camera_component)
ament_target_dependencies(camera_node rclcpp)
target_compile_options(camera_node PRIVATE ${_depz_warn})

# What cameras:=all asks: the cameras the SDK sees, one line each.
add_executable(list_cameras src/list_cameras.cpp)
target_link_libraries(list_cameras depz::depz)
target_compile_options(list_cameras PRIVATE ${_depz_warn})

# A camera's calibration into a file, for calibration:= (README, A calibration from a file).
add_executable(save_calibration src/save_calibration.cpp)
target_link_libraries(save_calibration depz_camera_component)
target_compile_options(save_calibration PRIVATE ${_depz_warn})

# A depth model's files downloaded before the robot is offline (README, Depth on the GPU).
add_executable(fetch_model src/fetch_model.cpp)
target_link_libraries(fetch_model depz_camera_component)
target_compile_options(fetch_model PRIVATE ${_depz_warn})

# What `ros2 run depz_camera doctor` says is missing. It takes the package's version from package.xml (and compares it with the
# SDK library it finds at run time), so a new version there makes cmake run again.
file(READ package.xml PACKAGE_XML)
string(REGEX MATCH "<version>([^<]+)</version>" DEPZ_CAMERA_VERSION_TAG "${PACKAGE_XML}")
set(DEPZ_CAMERA_VERSION "${CMAKE_MATCH_1}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS package.xml)
add_executable(doctor src/doctor.cpp)
target_compile_options(doctor PRIVATE ${_depz_warn})
target_compile_definitions(doctor PRIVATE DEPZ_CAMERA_PACKAGE_VERSION="${DEPZ_CAMERA_VERSION}")
target_link_libraries(doctor depz::depz depz::depz_inference)

# Installed, they find the SDK where they were linked (and the program the component beside it: lib/), or, for the .deb,
# in its folder lib/depz_camera_sdk/lib (DEPZ_PACKAGE).
if(DEPZ_PACKAGE)
  # the SDK in its own folder, lib/depz_camera_sdk/lib (packaging/build_deb.sh): not on a ROS shell's LD_LIBRARY_PATH
  set_target_properties(depz_camera_component PROPERTIES INSTALL_RPATH "$ORIGIN/depz_camera_sdk/lib")
  set_target_properties(camera_node list_cameras doctor fetch_model save_calibration
    PROPERTIES INSTALL_RPATH "$ORIGIN/..;$ORIGIN/../depz_camera_sdk/lib")
else()
  set_target_properties(depz_camera_component list_cameras doctor PROPERTIES INSTALL_RPATH_USE_LINK_PATH ON)
  set_target_properties(camera_node fetch_model save_calibration PROPERTIES INSTALL_RPATH_USE_LINK_PATH ON INSTALL_RPATH "$ORIGIN/..")
endif()
install(TARGETS depz_camera_component LIBRARY DESTINATION lib ARCHIVE DESTINATION lib RUNTIME DESTINATION bin)
install(TARGETS camera_node list_cameras doctor fetch_model save_calibration DESTINATION lib/${PROJECT_NAME})
# config/collision_monitor.yaml is written for this ROS distribution: Humble's Collision Monitor takes a polygon's points
# as a list of numbers, Jazzy's and later ones as a string (the text after "Jazzy and later:" on the points lines).
file(READ config/collision_monitor.yaml DEPZ_COLLISION_MONITOR_YAML)
if(NOT "$ENV{ROS_DISTRO}" STREQUAL "humble")
  string(REGEX REPLACE "points: \\[[^\n]*# Jazzy and later: (\"[^\"\n]*\")" "points: \\1"
    DEPZ_COLLISION_MONITOR_YAML "${DEPZ_COLLISION_MONITOR_YAML}")
endif()
set(DEPZ_COLLISION_MONITOR_PARAMS "${CMAKE_CURRENT_BINARY_DIR}/config/collision_monitor.yaml")
file(WRITE "${DEPZ_COLLISION_MONITOR_PARAMS}" "${DEPZ_COLLISION_MONITOR_YAML}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/collision_monitor.yaml)
install(DIRECTORY launch rviz DESTINATION share/${PROJECT_NAME})
install(DIRECTORY config DESTINATION share/${PROJECT_NAME} PATTERN collision_monitor.yaml EXCLUDE)
install(FILES "${DEPZ_COLLISION_MONITOR_PARAMS}" DESTINATION share/${PROJECT_NAME}/config)
install(FILES LICENSE DESTINATION share/${PROJECT_NAME})

# The contract test (colcon test, or ctest): the node on the SDK's tiny stereo recording. In the monorepo it finds
# contracts/recording/tiny_stereo.mkv itself; elsewhere give it: -DDEPZ_TEST_RECORDING=<a stereo .mkv>.
if(BUILD_TESTING)
  # The standard ROS lint tests (ament_lint_common: copyright, cppcheck, cpplint, flake8, lint_cmake, pep257,
  # uncrustify, xmllint) on everything the package holds: src/, test/, launch/, scripts/, this file, package.xml.
  find_package(ament_lint_auto REQUIRED)
  # cppcheck reads the gtest macros of test/ as syntax errors: it checks the node's own sources, src/, alone
  list(APPEND AMENT_LINT_AUTO_EXCLUDE ament_cmake_cppcheck)
  ament_lint_auto_find_test_dependencies()
  find_package(ament_cmake_cppcheck REQUIRED)
  ament_cppcheck(${CMAKE_CURRENT_SOURCE_DIR}/src INCLUDE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/src)

  find_package(ament_cmake_gtest REQUIRED)
  find_package(tf2_msgs REQUIRED)
  set(DEPZ_TEST_RECORDING "" CACHE FILEPATH "stereo recording the contract test plays (empty: the monorepo's contracts/recording)")
  ament_add_gtest(test_contract test/test_contract.cpp TIMEOUT 120 ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(test_contract PRIVATE src)
  target_compile_options(test_contract PRIVATE ${_depz_warn})
  target_link_libraries(test_contract depz_camera_component)
  ament_target_dependencies(test_contract rclcpp sensor_msgs diagnostic_msgs tf2_msgs)

  # The gate of "the same answer": the hashes of what the node says on the recording (test/answer_hash.txt), and its control, the
  # same run with one parameter changed, which passes only when the gate fails on the cloud.
  ament_add_gtest(answer_hash test/test_answer_hash.cpp TIMEOUT 120 ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(answer_hash PRIVATE src)
  target_compile_options(answer_hash PRIVATE ${_depz_warn})
  target_link_libraries(answer_hash depz_camera_component)
  ament_target_dependencies(answer_hash rclcpp sensor_msgs tf2_msgs)
  add_test(NAME answer_hash_control COMMAND answer_hash)
  set_tests_properties(answer_hash_control PROPERTIES
    TIMEOUT 120
    PASS_REGULAR_EXPRESSION "answer changed: /depz/points"
    # no recording (the public sources alone): answer_hash skips, and its control with it
    SKIP_REGULAR_EXPRESSION "\\[  SKIPPED \\]"
    ENVIRONMENT "DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING};DEPZ_ANSWER_ARGS=-p cloud_decimation:=2")

  # The stream's lifecycle (supervisor.hpp): the exit codes a node run alone asks for, with no camera opened.
  ament_add_gtest(lifecycle test/test_supervisor.cpp TIMEOUT 120 ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(lifecycle PRIVATE src)
  target_compile_options(lifecycle PRIVATE ${_depz_warn})
  target_link_libraries(lifecycle depz_camera_component)
  ament_target_dependencies(lifecycle rclcpp)

  # input:=ros: a node on the pair of another answers with the other's own bytes, where the calibration
  # changes too (the camera_info of a frame calibrates that frame)
  ament_add_gtest(input_ros test/test_input_ros.cpp TIMEOUT 120 ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(input_ros PRIVATE src)
  target_compile_options(input_ros PRIVATE ${_depz_warn})
  target_link_libraries(input_ros depz_camera_component)
  ament_target_dependencies(input_ros rclcpp sensor_msgs)

  # depth_model:=default on each kind of computer: the model and the engine that belong together, never the CPU's
  ament_add_gtest(gpu_depth test/test_gpu_depth.cpp TIMEOUT 60)
  target_include_directories(gpu_depth PRIVATE src)
  target_compile_options(gpu_depth PRIVATE ${_depz_warn})
  target_link_libraries(gpu_depth depz_camera_component)

  # a frame that cannot be published loses that frame alone: counted, in /diagnostics, the stream goes on
  ament_add_gtest(publish_errors test/test_publish_errors.cpp TIMEOUT 120 ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(publish_errors PRIVATE src)
  target_compile_options(publish_errors PRIVATE ${_depz_warn})
  target_link_libraries(publish_errors depz_camera_component)
  ament_target_dependencies(publish_errors rclcpp diagnostic_msgs)

  # a wide-angle lens (contracts/golden/kb4_fit.mkv) with every topic listened to: no FATAL, no camera_info
  set(DEPZ_TEST_WIDE_RECORDING "" CACHE FILEPATH
    "wide-angle recording the wide_lens test plays (empty: the monorepo's contracts/golden/kb4_fit.mkv)")
  ament_add_gtest(wide_lens test/test_wide_lens.cpp TIMEOUT 150
    ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING} DEPZ_TEST_WIDE_RECORDING=${DEPZ_TEST_WIDE_RECORDING})
  target_include_directories(wide_lens PRIVATE src)
  target_compile_options(wide_lens PRIVATE ${_depz_warn})
  target_link_libraries(wide_lens depz_camera_component)
  ament_target_dependencies(wide_lens rclcpp sensor_msgs diagnostic_msgs)

  # recalibration:= checked when the node starts, its mode and state in /diagnostics
  ament_add_gtest(recalibration test/test_recalibration.cpp TIMEOUT 240
    ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(recalibration PRIVATE src)
  target_compile_options(recalibration PRIVATE ${_depz_warn})
  target_link_libraries(recalibration depz_camera_component)
  ament_target_dependencies(recalibration rclcpp diagnostic_msgs)

  # the exposure parameters: written, read back, refused, kept through an unplug; the frames' metadata
  ament_add_gtest(exposure test/test_exposure.cpp TIMEOUT 240
    ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(exposure PRIVATE src)
  target_compile_options(exposure PRIVATE ${_depz_warn})
  target_link_libraries(exposure depz_camera_component)
  ament_target_dependencies(exposure rclcpp sensor_msgs diagnostic_msgs)

  # frame_rate: the mode a rate is, and a rate the camera has not stops the node
  ament_add_gtest(frame_rate test/test_frame_rate.cpp TIMEOUT 120
    ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(frame_rate PRIVATE src)
  target_compile_options(frame_rate PRIVATE ${_depz_warn})
  target_link_libraries(frame_rate depz_camera_component)
  ament_target_dependencies(frame_rate rclcpp diagnostic_msgs)

  # time_offset beside each picture and the cloud's field time, by each recording's eye layout
  ament_add_gtest(time_offset test/test_time_offset.cpp TIMEOUT 240
    ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(time_offset PRIVATE src)
  target_compile_options(time_offset PRIVATE ${_depz_warn})
  target_link_libraries(time_offset depz_camera_component)
  ament_target_dependencies(time_offset rclcpp sensor_msgs diagnostic_msgs)

  # calibration:= a file: read, its serial checked, said in /diagnostics; another camera's stops the node
  ament_add_gtest(calibration_file test/test_calibration_file.cpp TIMEOUT 420
    ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(calibration_file PRIVATE src)
  target_compile_options(calibration_file PRIVATE ${_depz_warn})
  target_link_libraries(calibration_file depz_camera_component)
  ament_target_dependencies(calibration_file rclcpp sensor_msgs diagnostic_msgs)

  # cloud_max_rate_hz:=3 makes the points 3 a second while the frames come at their own rate
  ament_add_gtest(cloud_rate test/test_cloud_rate.cpp TIMEOUT 120 ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(cloud_rate PRIVATE src)
  target_compile_options(cloud_rate PRIVATE ${_depz_warn})
  target_link_libraries(cloud_rate depz_camera_component)
  ament_target_dependencies(cloud_rate rclcpp sensor_msgs)

  # a camera that goes and comes back, or does not: the SDK's stand-in camera "unplugs" and is listed again
  ament_add_gtest(reconnect test/test_reconnect.cpp TIMEOUT 120 ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(reconnect PRIVATE src)
  target_compile_options(reconnect PRIVATE ${_depz_warn})
  target_link_libraries(reconnect depz_camera_component)
  ament_target_dependencies(reconnect rclcpp diagnostic_msgs)

  # slam:=true: off it adds nothing, without the library the node says so, and on a stand-in library whose camera drives a known
  # way: the frames of REP 105 and the axes of REP 103, the covariance, the path, the points, the map's services
  ament_add_gtest(slam test/test_slam.cpp TIMEOUT 240 ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(slam PRIVATE src)
  target_compile_options(slam PRIVATE ${_depz_warn})
  target_link_libraries(slam depz_camera_component)
  ament_target_dependencies(slam rclcpp geometry_msgs nav_msgs rosbag2_interfaces sensor_msgs std_srvs tf2 tf2_msgs
    diagnostic_msgs)
  if(DEPZ_SLAM_HEADER)
    add_library(slam_stand_in SHARED test/slam_stand_in.cpp)
    target_include_directories(slam_stand_in PRIVATE ${DEPZ_SLAM_HEADER})
    target_compile_options(slam_stand_in PRIVATE ${_depz_warn})
    target_link_libraries(slam_stand_in depz::depz)
    add_dependencies(slam slam_stand_in)
    target_compile_definitions(slam PRIVATE DEPZ_SLAM_STAND_IN="$<TARGET_FILE:slam_stand_in>")
  endif()

  # two nodes in two namespaces on the recording: each its own frames, /tf_static without cross-talk
  ament_add_gtest(two_nodes test/test_two_nodes.cpp TIMEOUT 120 ENV DEPZ_TEST_RECORDING=${DEPZ_TEST_RECORDING})
  target_include_directories(two_nodes PRIVATE src)
  target_compile_options(two_nodes PRIVATE ${_depz_warn})
  target_link_libraries(two_nodes depz_camera_component)
  ament_target_dependencies(two_nodes rclcpp sensor_msgs tf2_msgs)

  # Nav2's Collision Monitor on the node's points: the robot stops before a box, two legs and a covered lens (its own
  # test dependency: without nav2_collision_monitor the test is not built, saying so).
  find_package(nav2_collision_monitor QUIET)
  if(nav2_collision_monitor_FOUND)
    ament_add_gtest(collision_monitor test/test_collision_monitor.cpp TIMEOUT 240)
    target_include_directories(collision_monitor PRIVATE src)
    target_compile_options(collision_monitor PRIVATE ${_depz_warn})
    target_compile_definitions(collision_monitor PRIVATE
      DEPZ_COLLISION_MONITOR_PARAMS="${DEPZ_COLLISION_MONITOR_PARAMS}")
    target_link_libraries(collision_monitor depz_camera_component)
    ament_target_dependencies(collision_monitor rclcpp sensor_msgs geometry_msgs tf2_ros nav2_collision_monitor)
  else()
    message(STATUS "nav2_collision_monitor not found: the test collision_monitor is not built")
  endif()

  # mono8() against its formula, on images of every width: the loop under it is vectorized.
  ament_add_gtest(messages test/test_messages.cpp TIMEOUT 60)
  target_include_directories(messages PRIVATE src)
  target_compile_options(messages PRIVATE ${_depz_warn})
  target_link_libraries(messages depz_camera_component)
  ament_target_dependencies(messages sensor_msgs)

  # What the log and /diagnostics say while a depth model is downloaded and prepared
  add_executable(test_preparing test/test_preparing.cpp)
  target_include_directories(test_preparing PRIVATE src)
  target_compile_options(test_preparing PRIVATE ${_depz_warn})
  target_link_libraries(test_preparing depz_camera_component)
  ament_target_dependencies(test_preparing rclcpp diagnostic_msgs)
  ament_add_test(preparing COMMAND $<TARGET_FILE:test_preparing> GENERATE_RESULT_FOR_RETURN_CODE_ZERO)

  # The site pages (../docs/) are what scripts/gen_docs.py makes of ../README.md now, and the script holds what it promises:
  # plain Python, no ROS, a second each.
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  ament_add_test(docs_current
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/scripts/gen_docs.py --check
    GENERATE_RESULT_FOR_RETURN_CODE_ZERO)
  # doctor with no camera (the SDK's test switch lists none, so a plugged-in camera changes nothing),
  # and the stand-in camera
  ament_add_test(doctor
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test/test_doctor.py
      $<TARGET_FILE:doctor> ${DEPZ_TEST_RECORDING}
    GENERATE_RESULT_FOR_RETURN_CODE_ZERO)
  # fetch_model without network: the classical matcher, none, the usage, an unknown model
  ament_add_test(fetch_model
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test/test_fetch_model.py
      $<TARGET_FILE:fetch_model>
    GENERATE_RESULT_FOR_RETURN_CODE_ZERO)
  # Ctrl+C while the node downloads a model (a server that never ends its answer); left out where no engine runs the model
  ament_add_test(stop_download
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test/test_stop_download.py
      $<TARGET_FILE:camera_node>
    SKIP_RETURN_CODE 77 GENERATE_RESULT_FOR_RETURN_CODE_ZERO)
  # save_calibration with no camera: the usage, and a failure that writes no file
  ament_add_test(save_calibration
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test/test_save_calibration.py
      $<TARGET_FILE:save_calibration>
    GENERATE_RESULT_FOR_RETURN_CODE_ZERO)
  ament_add_test(docs_generator
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test/test_gen_docs.py
    GENERATE_RESULT_FOR_RETURN_CODE_ZERO)
  # every argument of every launch file reaches the nodes (ros2 launch says nothing of one that does not); nothing is started
  ament_add_test(launch_arguments
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test/test_launch_arguments.py
    SKIP_RETURN_CODE 77 GENERATE_RESULT_FOR_RETURN_CODE_ZERO)
endif()
ament_package()
