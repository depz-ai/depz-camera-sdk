# SPDX-License-Identifier: Apache-2.0
#
# No path of the machine that builds stays in what is built (__FILE__ in the asserts and the log; on
# Windows the linker's path of the .pdb too). scripts/machine_paths.py looks for them in the built files.

# The compiler's options that turn FOLDER into NAME in __FILE__. MSVC has no NAME: the folder is cut off
# (/d1trimfile; written with forward slashes it also takes the paths with backslashes, and no backslash
# has to survive another CMake project's strings).
function(depz_neutral_path_options out folder name)
  if(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(${out} "/d1trimfile:${folder}/" PARENT_SCOPE)
  else()
    set(${out} "-ffile-prefix-map=${folder}=${name}" PARENT_SCOPE)
  endif()
endfunction()

# For every target of this folder made after the call: FOLDER reads as NAME.
macro(depz_neutral_paths folder name)
  depz_neutral_path_options(_depz_neutral "${folder}" "${name}")
  add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:${_depz_neutral}>")
endmacro()

# Windows: a DLL names its .pdb by the file's name alone.
if(MSVC)
  add_link_options("/PDBALTPATH:%_PDB%")
endif()
