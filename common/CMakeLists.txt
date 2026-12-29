# Platform-neutral code, compiled for both targets.
add_library(common STATIC control.cpp log.cpp reassembler.cpp)
target_include_directories(common PUBLIC ${PROJECT_SOURCE_DIR})
