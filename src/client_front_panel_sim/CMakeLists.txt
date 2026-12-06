find_package(Threads REQUIRED)

# SDL2-free core library (always built on host so protocol, knob logic, and
# loopback Renode bridge client are unit-tested on every OS/sanitizer CI preset).
add_library(vso_client_front_panel_sim_core STATIC
  PanelProtocol.cpp
  KnobController.cpp
  RenodeBridgeClient.cpp
  include/vso/client_front_panel_sim/PanelProtocol.h
  include/vso/client_front_panel_sim/KnobController.h
  include/vso/client_front_panel_sim/RenodeBridgeClient.h
)

add_library(vso::client_front_panel_sim ALIAS vso_client_front_panel_sim_core)

target_include_directories(vso_client_front_panel_sim_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(vso_client_front_panel_sim_core
  PUBLIC
    vso::client_core
  PRIVATE
    Threads::Threads
)

if(WIN32)
  target_link_libraries(vso_client_front_panel_sim_core PRIVATE ws2_32)
endif()

target_compile_features(vso_client_front_panel_sim_core
  PUBLIC cxx_std_20
)

if(MSVC)
  target_compile_options(vso_client_front_panel_sim_core PRIVATE /W4 /WX)
else()
  target_compile_options(vso_client_front_panel_sim_core
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
  )
endif()

# Optional interactive SDL2 desktop application wrapping the core library.
find_package(SDL2 QUIET
  HINTS
    "${CMAKE_SOURCE_DIR}/.sdl2-portable"
    "${CMAKE_SOURCE_DIR}/.sdl2-portable/cmake"
)

if(NOT SDL2_FOUND)
  message(STATUS "SDL2 not found; built vso_client_front_panel_sim_core only (install sdl2 to build GUI).")
  return()
endif()

add_executable(client_front_panel_sim
  main.cpp
)

target_link_libraries(client_front_panel_sim
  PRIVATE
    vso::client_front_panel_sim
    SDL2::SDL2
)

if(TARGET SDL2::SDL2main)
  target_link_libraries(client_front_panel_sim PRIVATE SDL2::SDL2main)
endif()

if(WIN32)
  add_custom_command(TARGET client_front_panel_sim POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E
      $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:client_front_panel_sim>>,copy_if_different,true>
      $<TARGET_RUNTIME_DLLS:client_front_panel_sim>
      $<TARGET_FILE_DIR:client_front_panel_sim>
    COMMAND_EXPAND_LISTS
    COMMENT "Copying runtime DLLs (SDL2.dll) next to client_front_panel_sim"
  )
endif()

target_compile_features(client_front_panel_sim
  PRIVATE cxx_std_20
)

if(MSVC)
  target_compile_options(client_front_panel_sim PRIVATE /W4 /WX)
else()
  target_compile_options(client_front_panel_sim PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow)
endif()
