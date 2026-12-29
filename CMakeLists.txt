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
  add_subdirectory(leech)
  enable_testing()
  add_subdirectory(tests)
endif()
