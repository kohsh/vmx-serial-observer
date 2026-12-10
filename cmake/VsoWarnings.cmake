# Project-wide warning policy for VSO-owned targets and sources.
#
# Every first-party C or C++ target opts in through one of these helpers
# instead of repeating flag lists. Third-party code (STM32CubeF4, FreeRTOS,
# fetched host libraries) is never passed to them.

# ==== Flag Sets ===============================================================

# Strict C11 warnings for project-owned C sources (host and firmware).
set(VSO_STRICT_C_WARNING_FLAGS
  -Wall -Wextra -Wpedantic -Werror -Wshadow -Wmissing-prototypes -Wstrict-prototypes
)

# Strict C++20 warnings for project-owned host libraries and executables.
set(VSO_STRICT_CXX_WARNING_FLAGS
  -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
)

# Basic C++20 warnings: the strict set without -Wmissing-declarations and
# -Wdeprecated, for code whose framework defines free functions without prior
# declarations (GoogleTest TEST() bodies, SDL's main()).
set(VSO_BASIC_CXX_WARNING_FLAGS
  -Wall -Wextra -Wpedantic -Werror -Wshadow
)

# MSVC equivalent used for every level above.
set(VSO_MSVC_WARNING_FLAGS /W4 /WX)

# ==== Helper Functions ========================================================

# vso_enable_strict_c_warnings(<target>)
#   Adds VSO_STRICT_C_WARNING_FLAGS (or /W4 /WX on MSVC) as PRIVATE options.
function(vso_enable_strict_c_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE ${VSO_MSVC_WARNING_FLAGS})
  else()
    target_compile_options(${target} PRIVATE ${VSO_STRICT_C_WARNING_FLAGS})
  endif()
endfunction()

# vso_enable_strict_c_warnings_on_sources(<source>...)
#   Applies VSO_STRICT_C_WARNING_FLAGS to individual sources only, for targets
#   that also compile vendor or runtime-stub files that must stay unflagged.
#   Like set_source_files_properties(), it affects the calling directory.
function(vso_enable_strict_c_warnings_on_sources)
  set_source_files_properties(${ARGN}
    DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    PROPERTIES
      COMPILE_OPTIONS "${VSO_STRICT_C_WARNING_FLAGS}"
  )
endfunction()

# vso_enable_strict_cxx_warnings(<target> [BASIC])
#   Adds VSO_STRICT_CXX_WARNING_FLAGS (or VSO_BASIC_CXX_WARNING_FLAGS with
#   BASIC; /W4 /WX on MSVC) as PRIVATE options.
function(vso_enable_strict_cxx_warnings target)
  cmake_parse_arguments(PARSE_ARGV 1 _vso "BASIC" "" "")
  if(MSVC)
    target_compile_options(${target} PRIVATE ${VSO_MSVC_WARNING_FLAGS})
  elseif(_vso_BASIC)
    target_compile_options(${target} PRIVATE ${VSO_BASIC_CXX_WARNING_FLAGS})
  else()
    target_compile_options(${target} PRIVATE ${VSO_STRICT_CXX_WARNING_FLAGS})
  endif()
endfunction()
