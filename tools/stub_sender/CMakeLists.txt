# Also used by tests.
add_library(clip STATIC clip.cpp)
target_link_libraries(clip PUBLIC common PRIVATE PkgConfig::AVCODEC)

add_executable(stub_sender main.cpp)
target_link_libraries(stub_sender PRIVATE clip posix_net)
