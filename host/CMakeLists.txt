add_executable(host main.cpp)
target_link_libraries(host PRIVATE common)
# SYSTEM: AMF's headers are not clean under -Wall.
target_include_directories(host SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/amf/public/include)
target_compile_definitions(host PRIVATE
  _WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)

if(MINGW)
  # One self-contained exe: static libstdc++, libgcc and winpthreads.
  target_link_options(host PRIVATE -static)
endif()
