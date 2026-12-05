find_package(SDL2 QUIET)

if(NOT SDL2_FOUND)
  message(STATUS "SDL2 not found; skipping optional client_front_panel_sim target (install sdl2 to enable).")
  return()
endif()

add_executable(client_front_panel_sim
  main.cpp
)

target_link_libraries(client_front_panel_sim
  PRIVATE
    vso::client_core
    SDL2::SDL2
)

if(WIN32)
  target_link_libraries(client_front_panel_sim PRIVATE ws2_32)
endif()

target_compile_features(client_front_panel_sim
  PRIVATE cxx_std_20
)

if(MSVC)
  target_compile_options(client_front_panel_sim PRIVATE /W4 /WX)
else()
  target_compile_options(client_front_panel_sim PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow)
endif()
