# The DEPZ cameras' bodies for a robot's description: no code, the xacro files and a launch file
# (README, On a robot). Its own package, so that a robot's description needs neither the driver nor the SDK.
cmake_minimum_required(VERSION 3.16)
project(depz_description NONE)

find_package(ament_cmake REQUIRED)

install(DIRECTORY launch urdf DESTINATION share/${PROJECT_NAME})
install(FILES LICENSE DESTINATION share/${PROJECT_NAME})

if(BUILD_TESTING)
  # the standard ROS lint tests on what the package holds (launch/, test/, this file, package.xml)
  find_package(ament_lint_auto REQUIRED)
  ament_lint_auto_find_test_dependencies()
  # xacro on every model, urdfdom reads it, the node's frames only with optical_frames:=true;
  # skipped (77) where xacro is not on PATH
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  ament_add_test(description
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test/test_description.py
    SKIP_RETURN_CODE 77
    GENERATE_RESULT_FOR_RETURN_CODE_ZERO)
endif()
ament_package()
