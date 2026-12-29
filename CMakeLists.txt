cmake_minimum_required(VERSION 3.25)
project(leech LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra)
endif()

add_subdirectory(common)

if(WIN32)
  add_subdirectory(host)
else()
  find_package(Threads REQUIRED)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(AVCODEC REQUIRED IMPORTED_TARGET libavcodec libavutil)
  pkg_check_modules(LEECH_DEPS REQUIRED IMPORTED_TARGET sdl3 libva libdrm egl glesv2 libpipewire-0.3)

  add_subdirectory(leech)
  add_subdirectory(tools/stub_sender)
  enable_testing()
  add_subdirectory(tests)
endif()
