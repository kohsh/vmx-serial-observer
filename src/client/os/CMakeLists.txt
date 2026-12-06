add_library(vso_freertos_os STATIC
  os_freertos.c
  os_freertos.h
)

add_library(vso::freertos_os ALIAS vso_freertos_os)

target_include_directories(vso_freertos_os
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include/freertos
)

# FreeRTOS kernel headers are strictly PRIVATE — never leaked to application or driver targets.
target_link_libraries(vso_freertos_os
  PUBLIC
    vso::hal_if
  PRIVATE
    vso::stm32_hal
    freertos_kernel
)

target_compile_features(vso_freertos_os PUBLIC c_std_11)
target_compile_options(vso_freertos_os PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow -Wmissing-prototypes -Wstrict-prototypes)
