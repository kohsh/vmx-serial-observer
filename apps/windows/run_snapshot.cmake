# Runs VsoMixer.exe with a snapshot flag and checks it wrote the image: the
# Windows.Snapshot.* tests (apps/windows/CMakeLists.txt).
#
# cmake -DEXE=<VsoMixer.exe> -DFLAG=<--snapshot|--snapshot-settings>
#       -DPNG=<output.png> -P run_snapshot.cmake

if(NOT EXISTS "${EXE}")
  message(FATAL_ERROR "${EXE} is missing: build the windows-app preset first.")
endif()

file(REMOVE "${PNG}")
execute_process(
  COMMAND "${EXE}" "${FLAG}" "${PNG}"
  RESULT_VARIABLE result
  TIMEOUT 90
)

if(NOT result EQUAL 0 OR NOT EXISTS "${PNG}")
  # The app logs unhandled exceptions here (it is a WinExe: no console).
  set(crash_log "$ENV{TEMP}/VsoMixer-crash.log")
  if(EXISTS "${crash_log}")
    file(READ "${crash_log}" crash)
    message("${crash_log}:\n${crash}")
  endif()
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "VsoMixer ${FLAG} failed: ${result}")
  endif()
  message(FATAL_ERROR "VsoMixer ${FLAG} wrote no image at ${PNG}")
endif()

file(SIZE "${PNG}" size)
message(STATUS "VsoMixer ${FLAG}: ${PNG} (${size} bytes)")
