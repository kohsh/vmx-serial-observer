# Targets:
# - vso_mixer_mock (`vso::mixer_mock`): MockVolumeMixer, a synthetic
#   vmx::VolumeMixer with two devices and two sessions and animated peak
#   meters, for `server --mock-mixer`, tests and app previews. Only
#   MockVolumeMixer.h is public; the device and session classes stay private.

# ==== Dependencies (FetchContent / find_package) ==============================

# vmx is fetched with the shared host dependencies (cmake/VsoHostDeps.cmake).

# ==== Sources =================================================================

set(vso_mixer_mock_sources
  MockAudioDevice.cpp
  MockAudioDevice.h
  MockAudioSession.cpp
  MockAudioSession.h
  MockVolumeMixer.cpp
  include/vso/mixer_mock/MockVolumeMixer.h
)

# ==== Target Definition =======================================================

add_library(vso_mixer_mock STATIC ${vso_mixer_mock_sources})
add_library(vso::mixer_mock ALIAS vso_mixer_mock)

# ==== Include Directories =====================================================

target_include_directories(vso_mixer_mock
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_mixer_mock
  PUBLIC vmx::core
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_mixer_mock PUBLIC cxx_std_20)
vso_enable_strict_cxx_warnings(vso_mixer_mock)
