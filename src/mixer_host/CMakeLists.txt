# Targets:
# - vso_mixer_host (`vso::mixer_host`): MixerHost, the owner of the process's
#   single vmx::VolumeMixer, and PeakRateRequest, the RAII peak rate request
#   each consumer holds instead of setting the mixer-wide peak period itself.
#   PeakRateArbiter stays private.

# ==== Dependencies (FetchContent / find_package) ==============================

# vmx is fetched with the shared host dependencies (cmake/VsoHostDeps.cmake).

# ==== Sources =================================================================

set(vso_mixer_host_sources
  MixerHost.cpp
  PeakRateArbiter.cpp
  PeakRateArbiter.h
  PeakRateRequest.cpp
  include/vso/mixer_host/MixerHost.h
  include/vso/mixer_host/PeakRateRequest.h
)

# ==== Target Definition =======================================================

add_library(vso_mixer_host STATIC ${vso_mixer_host_sources})
add_library(vso::mixer_host ALIAS vso_mixer_host)

# ==== Include Directories =====================================================

target_include_directories(vso_mixer_host
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_mixer_host
  PUBLIC vmx::core
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_mixer_host PUBLIC cxx_std_20)
vso_enable_strict_cxx_warnings(vso_mixer_host)
