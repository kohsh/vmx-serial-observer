# Targets:
# - vso_app_core (`vso::app_core`): AppCore, the one binding-friendly object
#   the native host apps (macOS Swift, Windows C++/CLI) bind to. It owns the
#   shared MixerHost, the app UI's LocalMixerObserver and the ClientHost.

# ==== Dependencies (FetchContent / find_package) ==============================

# All dependencies are first-party targets.

# ==== Sources =================================================================

set(vso_app_core_sources
  AppCore.cpp
  include/vso/app_core/AppCore.h
  include/vso/app_core/AppSettings.h
)

# ==== Target Definition =======================================================

add_library(vso_app_core STATIC ${vso_app_core_sources})
add_library(vso::app_core ALIAS vso_app_core)

# ==== Include Directories =====================================================

target_include_directories(vso_app_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_app_core
  PUBLIC vso::local_mixer
  PUBLIC vso::host_service
  PRIVATE vso::mixer_mock
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_app_core PUBLIC cxx_std_20)
vso_enable_strict_cxx_warnings(vso_app_core)
