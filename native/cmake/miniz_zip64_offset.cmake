# SPDX-License-Identifier: Apache-2.0
#
# Run as miniz's PATCH_COMMAND (cmake -P, in its source folder): one fix to miniz 3.0.2's
# central-directory check. With a 32-bit compressed size it bounds-checks the 32-bit local
# header offset as it stands, also when that field is the zip64 marker 0xFFFFFFFF (the real
# offset in the zip64 extra field, which miniz reads later): such a valid archive - NVIDIA's
# tensorrt_cu12_libs wheel, 4.3 GB, writes the marker for every entry after the first 4 GiB
# of its listing - is refused as corrupted. The check is kept for a real 32-bit offset.
set(_file "${CMAKE_CURRENT_SOURCE_DIR}/miniz.c")
file(READ "${_file}" _src)
set(_old "            if (comp_size != MZ_UINT32_MAX)\n            {\n                if (((mz_uint64)MZ_READ_LE32(p + MZ_ZIP_CDH_LOCAL_HEADER_OFS)")
set(_new "            if ((comp_size != MZ_UINT32_MAX) && (MZ_READ_LE32(p + MZ_ZIP_CDH_LOCAL_HEADER_OFS) != MZ_UINT32_MAX))\n            {\n                if (((mz_uint64)MZ_READ_LE32(p + MZ_ZIP_CDH_LOCAL_HEADER_OFS)")
string(FIND "${_src}" "${_new}" _done)
if(_done EQUAL -1)
  string(FIND "${_src}" "${_old}" _at)
  if(_at EQUAL -1)
    message(FATAL_ERROR "miniz_zip64_offset.cmake: the check to fix is not in ${_file}")
  endif()
  string(REPLACE "${_old}" "${_new}" _src "${_src}")
  file(WRITE "${_file}" "${_src}")
endif()
