# Targets:
# - vmxdeck_mixer_mock (`vmxdeck::mixer_mock`): MockVolumeMixer, a synthetic
#   vmx::VolumeMixer with two devices and two sessions and animated peak
#   meters, for `server --mock-mixer`, tests and app previews. Only
#   MockVolumeMixer.h is public; the device and session classes stay private.

# ==== Dependencies (FetchContent / find_package) ==============================

# vmx is fetched with the shared host dependencies (cmake/VmxDeckHostDeps.cmake).

# ==== Sources =================================================================

set(vmxdeck_mixer_mock_sources
  MockAudioDevice.cpp
  MockAudioDevice.h
  MockAudioSession.cpp
  MockAudioSession.h
  MockVolumeMixer.cpp
  include/vmxdeck/mixer_mock/MockVolumeMixer.h
)

# ==== Target Definition =======================================================

add_library(vmxdeck_mixer_mock STATIC ${vmxdeck_mixer_mock_sources})
add_library(vmxdeck::mixer_mock ALIAS vmxdeck_mixer_mock)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_mixer_mock
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_mixer_mock
  PUBLIC vmx::core
)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_mixer_mock PUBLIC cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_mixer_mock)
