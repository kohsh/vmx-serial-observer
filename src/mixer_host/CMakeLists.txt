# Targets:
# - vmxdeck_mixer_host (`vmxdeck::mixer_host`): MixerHost, the owner of the process's
#   single vmx::VolumeMixer, and PeakRateRequest, the RAII peak rate request
#   each consumer holds instead of setting the mixer-wide peak period itself.
#   PeakRateArbiter stays private.

# ==== Dependencies (FetchContent / find_package) ==============================

# vmx is fetched with the shared host dependencies (cmake/VmxDeckHostDeps.cmake).

# ==== Sources =================================================================

set(vmxdeck_mixer_host_sources
  MixerHost.cpp
  PeakRateArbiter.cpp
  PeakRateArbiter.h
  PeakRateRequest.cpp
  include/vmxdeck/mixer_host/MixerHost.h
  include/vmxdeck/mixer_host/PeakRateRequest.h
)

# ==== Target Definition =======================================================

add_library(vmxdeck_mixer_host STATIC ${vmxdeck_mixer_host_sources})
add_library(vmxdeck::mixer_host ALIAS vmxdeck_mixer_host)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_mixer_host
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_mixer_host
  PUBLIC vmx::core
)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_mixer_host PUBLIC cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_mixer_host)
