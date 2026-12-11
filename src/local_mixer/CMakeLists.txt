# Targets:
# - vso_local_mixer (`vso::local_mixer`): LocalMixerObserver, the native app
#   UI's own observer of the shared mixer (MixerHost), with a UI-grade model
#   (full names, icons, float volumes) read through a pull API. The model types
#   (LocalMixerTypes.h) are public; the state and the vmx adapters are private.

# ==== Dependencies (FetchContent / find_package) ==============================

# vmx is fetched with the shared host dependencies (cmake/VsoHostDeps.cmake).

# ==== Sources =================================================================

set(vso_local_mixer_sources
  DeviceAdapter.cpp
  DeviceAdapter.h
  LocalMixerConversions.h
  LocalMixerObserver.cpp
  LocalMixerState.cpp
  LocalMixerState.h
  MixerAdapter.cpp
  MixerAdapter.h
  SessionAdapter.cpp
  SessionAdapter.h
  include/vso/local_mixer/LocalMixerObserver.h
  include/vso/local_mixer/LocalMixerTypes.h
)

# ==== Target Definition =======================================================

add_library(vso_local_mixer STATIC ${vso_local_mixer_sources})
add_library(vso::local_mixer ALIAS vso_local_mixer)

# ==== Include Directories =====================================================

target_include_directories(vso_local_mixer
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_local_mixer
  PUBLIC vso::mixer_host
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_local_mixer PUBLIC cxx_std_20)
vso_enable_strict_cxx_warnings(vso_local_mixer)
