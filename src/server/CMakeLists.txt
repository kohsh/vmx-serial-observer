get_filename_component(root_include_dir ${CMAKE_CURRENT_SOURCE_DIR}/../../include ABSOLUTE)

include(FetchContent)

# --- Fetch CLI11 --------------------------------------------------------------
set(CLI11_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CLI11_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CLI11_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(CLI11_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  cli11
  GIT_REPOSITORY https://github.com/CLIUtils/CLI11
  GIT_TAG        v2.7.2
)
FetchContent_MakeAvailable(cli11)
# ------------------------------------------------------------------------------

# --- Fetch fmt ----------------------------------------------------------------
set(FMT_DOC OFF CACHE BOOL "" FORCE)
set(FMT_TEST OFF CACHE BOOL "" FORCE)
set(FMT_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  fmt
  GIT_REPOSITORY https://github.com/fmtlib/fmt
  GIT_TAG        12.2.1
)
FetchContent_MakeAvailable(fmt)
# ------------------------------------------------------------------------------

# --- Fetch vmx ----------------------------------------------------------------
FetchContent_Declare(
  vmx
  GIT_REPOSITORY https://github.com/kohsh/vmx.git
  GIT_TAG        v0.2.0
)
FetchContent_MakeAvailable(vmx)
# ------------------------------------------------------------------------------

add_executable(server
  main.cpp
)

target_link_libraries(server
  PRIVATE CLI11::CLI11
  PRIVATE fmt::fmt
  PRIVATE vmx::core
)

target_compile_features(server
  PUBLIC cxx_std_20
)

if (MSVC)
  target_compile_options(server
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(server
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
  )
endif()

target_include_directories(server
  PRIVATE ${root_include_dir}
)

if (APPLE)
  target_link_options(server PRIVATE
    "LINKER:-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_SOURCE_DIR}/Info.plist"
  )
  set_property(TARGET server APPEND PROPERTY
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist"
  )
  add_custom_command(TARGET server POST_BUILD
    COMMAND codesign --force --sign - $<TARGET_FILE:server>
    COMMENT "Ad-hoc signing server to bind embedded Info.plist"
  )
endif()
