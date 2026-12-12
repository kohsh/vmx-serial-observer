# Script mode (cmake -P): copies the headers (*.h, *.hpp) under each
# directory in INCLUDE_DIRS ('|'-separated) into DEST, keeping their
# relative paths, after clearing DEST. Used by vmxdeck_app_core_sdk.

if (NOT DEFINED INCLUDE_DIRS OR NOT DEFINED DEST)
  message(FATAL_ERROR "copy_headers.cmake needs INCLUDE_DIRS and DEST")
endif()

file(REMOVE_RECURSE "${DEST}")
string(REPLACE "|" ";" _dirs "${INCLUDE_DIRS}")
list(REMOVE_DUPLICATES _dirs)
foreach(_dir IN LISTS _dirs)
  if (NOT IS_DIRECTORY "${_dir}")
    continue()
  endif()
  file(GLOB_RECURSE _headers RELATIVE "${_dir}" "${_dir}/*.h" "${_dir}/*.hpp")
  foreach(_header IN LISTS _headers)
    get_filename_component(_sub "${_header}" DIRECTORY)
    file(COPY "${_dir}/${_header}" DESTINATION "${DEST}/${_sub}")
  endforeach()
endforeach()
