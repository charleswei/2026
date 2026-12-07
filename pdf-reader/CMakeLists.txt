cmake_minimum_required(VERSION 3.16)
project(zhijian LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET gtk+-3.0)
pkg_check_modules(POPPLER REQUIRED IMPORTED_TARGET poppler-glib)

add_executable(zhijian src/main.cpp)
target_link_libraries(zhijian PRIVATE PkgConfig::GTK3 PkgConfig::POPPLER)
target_compile_options(zhijian PRIVATE -Wall -Wextra -Wpedantic)

add_custom_command(
  TARGET zhijian POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_SOURCE_DIR}/samples
          $<TARGET_FILE_DIR:zhijian>/samples
  VERBATIM)
