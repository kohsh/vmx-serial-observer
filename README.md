# VMX Serial Observer

This project contains the following:
- Host user-mode application (Windows and macOS) that acts as a server for VMX interactions over a serial protocol
- STM32 embedded application that serves as a client to the serial protocol and acts as a "front-end" for the volume mixer

## Prerequisites

- **Common:** CMake 3.21+ and Git
- **Host (`VSO_TARGET=host`):** A C++20 compiler (MSVC on Windows, Xcode Command Line Tools / Apple Clang on macOS)
- **Firmware (`VSO_TARGET=firmware`, STM32F411CE):**
  - **[Arm GNU Toolchain](https://developer.arm.com/Tools%20and%20Software/GNU%20Toolchain)** (`arm-none-eabi-gcc`, `arm-none-eabi-objcopy`, `arm-none-eabi-size`, etc.)
  - Ensure the toolchain's `bin/` directory is on your `PATH` (for example on macOS: `/Applications/ArmGNUToolchain/<version>/arm-none-eabi/bin`), or pass its root directory explicitly via `-DSTM32_TOOLCHAIN_PATH=<path/to/arm-none-eabi>`.
  - *(Note: STM32CubeF4 CMSIS and HAL sources are fetched automatically by `stm32-cmake` during CMake configure.)*

## Building

The CMake project separates builds by toolchain (`VSO_TARGET=host` vs. `VSO_TARGET=firmware`) using [`CMakePresets.json`](CMakePresets.json).

Available presets:
- **Host:** `host-debug`, `host-release`, `host-asan`, `host-tsan`
- **Firmware (STM32F411CE):** `firmware-debug`, `firmware-release`

```console
# Host build
cmake --preset host-debug
cmake --build --preset host-debug --parallel

# Firmware build
cmake --preset firmware-debug
cmake --build --preset firmware-debug --parallel
```

Or configure manually without presets:

```console
cmake -S . -B build/host-debug -DVSO_TARGET=host -DCMAKE_BUILD_TYPE=Debug
cmake -S . -B build/firmware-debug -DVSO_TARGET=firmware -DCMAKE_BUILD_TYPE=Debug

cmake --build build/host-debug --parallel
cmake --build build/firmware-debug --parallel
```

> **_NOTE:_** Some generators like Visual Studio do not play nicely with the STM32 toolchain used in the firmware build. Recommended generators when building firmware from Windows are: MinGW Makefiles, Ninja, or NMake Makefiles.
