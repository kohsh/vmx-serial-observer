find_package(SDL2 QUIET)

if(NOT SDL2_FOUND)
  message(STATUS "SDL2 not found; skipping optional vso_front_panel target (install sdl2 to enable).")
  return()
endif()

add_executable(vso_front_panel
  main.cpp
)

target_link_libraries(vso_front_panel
  PRIVATE
    vso::client_core
    SDL2::SDL2
)

if(WIN32)
  target_link_libraries(vso_front_panel PRIVATE ws2_32)
endif()

target_compile_features(vso_front_panel
  PRIVATE cxx_std_20
)

if(MSVC)
  target_compile_options(vso_front_panel PRIVATE /W4 /WX)
else()
  target_compile_options(vso_front_panel PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow)
endif()
