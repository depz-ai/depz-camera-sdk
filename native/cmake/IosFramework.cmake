# SPDX-License-Identifier: Apache-2.0
#
# depz_ios_framework(<shared library target>): iOS takes code of an app only as frameworks in
# <App>/Frameworks, side by side: <name>.framework/<name>, install name @rpath/<name>.framework/<name>.
# (The Info.plist's MinimumOSVersion, which CMake's template lacks, is added by
# packages/depz-camera-sdk-swift/tools/build_native_ios.sh.)
include_guard(GLOBAL)
function(depz_ios_framework target)
  string(REPLACE "_" "-" id "${target}")  # a bundle identifier has no underscore
  set_target_properties(${target} PROPERTIES
    FRAMEWORK TRUE
    PREFIX "" SUFFIX ""
    MACOSX_FRAMEWORK_IDENTIFIER "ai.depz.sdk.${id}"
    MACOSX_FRAMEWORK_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_FRAMEWORK_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    INSTALL_NAME_DIR "@rpath"
    BUILD_WITH_INSTALL_RPATH ON
    INSTALL_RPATH "@loader_path/..")
endfunction()
