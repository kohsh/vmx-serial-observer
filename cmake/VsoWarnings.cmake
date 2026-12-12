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

# Linker warnings are errors too (for example Apple's "ignoring duplicate
# libraries"). Executables and shared libraries only: an archive has no link
# step. LINKER: becomes -Wl, or the MSVC spelling as the toolchain needs; ld64
# and Apple's ld spell the flag differently from GNU ld, lld and wasm-ld.
if(MSVC)
  set(VSO_FATAL_LINK_WARNING_FLAGS /WX)
elseif(APPLE)
  set(VSO_FATAL_LINK_WARNING_FLAGS LINKER:-fatal_warnings)
else()
  set(VSO_FATAL_LINK_WARNING_FLAGS LINKER:--fatal-warnings)
endif()

# GCC's -Wextra flags a designated initializer that leaves out a member with
# no default member initializer; Clang 19 and later moved that check to its
# own flag, outside -Wextra. Turn it on where the compiler has it, so a Clang
# build (macOS, Emscripten) fails where the Linux GCC build would. Firmware
# builds have no C++ enabled and skip the check.
get_property(_vso_languages GLOBAL PROPERTY ENABLED_LANGUAGES)
if(CXX IN_LIST _vso_languages)
  include(CheckCXXCompilerFlag)
  check_cxx_compiler_flag(-Wmissing-designated-field-initializers
    VSO_HAVE_WMISSING_DESIGNATED_FIELD_INITIALIZERS
  )
  if(VSO_HAVE_WMISSING_DESIGNATED_FIELD_INITIALIZERS)
    list(APPEND VSO_STRICT_CXX_WARNING_FLAGS
      -Wmissing-designated-field-initializers
    )
    list(APPEND VSO_BASIC_CXX_WARNING_FLAGS
      -Wmissing-designated-field-initializers
    )
  endif()
endif()

# ==== Helper Functions ========================================================

# vso_make_third_party_available(<name>...)
#   FetchContent_MakeAvailable() for dependencies we don't own. Their CMake
#   files are exempt from CMake's "strict" checks (CMake 4.5 and later): with
#   author warnings as errors those turn on, and flag upstream code such as
#   GoogleTest's include_directories(). Older CMake has no such checks, and
#   this is plain FetchContent_MakeAvailable() there.
#
#   A function runs with the diagnostic settings in force where it was
#   defined, not where it is called, so setting them around the call would
#   not reach the add_subdirectory() inside FetchContent_MakeAvailable().
#   FetchContent is (re)included with the checks off instead, which redefines
#   its functions under that setting; our own CMake files stay strict.
macro(vso_make_third_party_available)
  if(COMMAND cmake_diagnostic)
    cmake_diagnostic(PUSH)
    cmake_diagnostic(SET CMD_STRICT IGNORE RECURSE)
    include(FetchContent)
    cmake_diagnostic(POP)
  endif()
  FetchContent_MakeAvailable(${ARGN})
endmacro()

# vso_silence_third_party_warnings(<target>...)
#   Turns compiler warnings off for fetched third-party targets that we build
#   but don't own (SDL2 uses APIs that newer SDKs deprecate). Existing targets
#   only; a missing one is skipped.
function(vso_silence_third_party_warnings)
  foreach(target IN LISTS ARGN)
    if(TARGET ${target})
      if(MSVC)
        target_compile_options(${target} PRIVATE /w)
      else()
        target_compile_options(${target} PRIVATE -w)
      endif()
    endif()
  endforeach()
endfunction()

# vso_enable_fatal_link_warnings(<target>)
#   Adds VSO_FATAL_LINK_WARNING_FLAGS as PRIVATE link options. The target
#   helpers below call it; call it directly for a target whose warnings are
#   set per source (the firmware image).
function(vso_enable_fatal_link_warnings target)
  target_link_options(${target} PRIVATE ${VSO_FATAL_LINK_WARNING_FLAGS})
endfunction()

# vso_enable_strict_c_warnings(<target>)
#   Adds VSO_STRICT_C_WARNING_FLAGS (or /W4 /WX on MSVC) as PRIVATE options,
#   and makes the target's linker warnings errors.
function(vso_enable_strict_c_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE ${VSO_MSVC_WARNING_FLAGS})
  else()
    target_compile_options(${target} PRIVATE ${VSO_STRICT_C_WARNING_FLAGS})
  endif()
  vso_enable_fatal_link_warnings(${target})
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
#   BASIC; /W4 /WX on MSVC) as PRIVATE options, and makes the target's linker
#   warnings errors.
function(vso_enable_strict_cxx_warnings target)
  cmake_parse_arguments(PARSE_ARGV 1 _vso "BASIC" "" "")
  if(MSVC)
    target_compile_options(${target} PRIVATE ${VSO_MSVC_WARNING_FLAGS})
  elseif(_vso_BASIC)
    target_compile_options(${target} PRIVATE ${VSO_BASIC_CXX_WARNING_FLAGS})
  else()
    target_compile_options(${target} PRIVATE ${VSO_STRICT_CXX_WARNING_FLAGS})
  endif()
  vso_enable_fatal_link_warnings(${target})
endfunction()
