cmake_minimum_required(VERSION 3.16)
project(devdrv VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(devdrv_core
  src/classify.cpp
  src/suggest.cpp
  src/report.cpp
  src/demo.cpp
  src/console.cpp
  src/catalog.cpp
)
target_include_directories(devdrv_core PUBLIC include)

add_executable(devdrv src/main.cpp)
target_link_libraries(devdrv PRIVATE devdrv_core)

if(WIN32)
  target_sources(devdrv PRIVATE src/win_device.cpp src/win_update.cpp src/win_gui.cpp)
  target_include_directories(devdrv PRIVATE src)
  target_compile_definitions(devdrv PRIVATE _WIN32_WINNT=0x0601)
  target_link_libraries(devdrv PRIVATE setupapi cfgmgr32 ole32 oleaut32 advapi32 user32 gdi32 msimg32 shell32)
  if(NOT MSVC)
    # Keep the C++ runtime inside the exe so Explorer can start it without MinGW's DLLs.
    target_link_options(devdrv PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
else()
  target_sources(devdrv PRIVATE src/scan_stub.cpp)
endif()

add_executable(devdrv_tests tests/logic_test.cpp)
target_link_libraries(devdrv_tests PRIVATE devdrv_core)

function(devdrv_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /utf-8 /W4)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    if(WIN32)
      target_compile_options(${target} PRIVATE -finput-charset=UTF-8 -fexec-charset=UTF-8)
    endif()
  endif()
endfunction()

devdrv_warnings(devdrv_core)
devdrv_warnings(devdrv)
devdrv_warnings(devdrv_tests)

enable_testing()
add_test(NAME logic COMMAND devdrv_tests)
