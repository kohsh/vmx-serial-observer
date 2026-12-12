# Shared external host dependencies, hoisted so no library has an implicit
# `add_subdirectory()` ordering dependency on another:
# - `CLI11` and `fmt`, used by both `server` and `server_test_client`
# - `vmx`, used by `mixer_mock` and `server`
function(vmxdeck_fetch_shared_host_deps)
  include(FetchContent)

  # --- Fetch CLI11 ------------------------------------------------------------
  set(CLI11_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(CLI11_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(CLI11_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(CLI11_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    cli11
    GIT_REPOSITORY https://github.com/CLIUtils/CLI11
    GIT_TAG        v2.7.2
  )
  vmxdeck_make_third_party_available(cli11)

  # --- Fetch fmt --------------------------------------------------------------
  set(FMT_DOC OFF CACHE BOOL "" FORCE)
  set(FMT_TEST OFF CACHE BOOL "" FORCE)
  set(FMT_INSTALL OFF CACHE BOOL "" FORCE)
  set(FMT_SYSTEM_HEADERS ON CACHE BOOL "" FORCE)
  FetchContent_Declare(
    fmt
    GIT_REPOSITORY https://github.com/fmtlib/fmt
    GIT_TAG        12.2.1
  )
  vmxdeck_make_third_party_available(fmt)

  # --- Fetch vmx --------------------------------------------------------------
  FetchContent_Declare(
    vmx
    GIT_REPOSITORY https://github.com/kohsh/vmx.git
    GIT_TAG        v0.2.0
  )
  vmxdeck_make_third_party_available(vmx)
endfunction()
