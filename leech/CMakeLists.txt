# Sockets, also used by the Linux tools.
add_library(posix_net STATIC net.cpp)
target_link_libraries(posix_net PUBLIC common)

# Everything but main(), so tests can link it.
add_library(leech_core STATIC
  audio_buffer.cpp audio_output.cpp control_channel.cpp decoder.cpp gl_program.cpp keyboard.cpp
  overlay.cpp receiver.cpp renderer.cpp stats.cpp)
target_link_libraries(leech_core PUBLIC
  common posix_net PkgConfig::AVCODEC PkgConfig::LEECH_DEPS Threads::Threads)

add_executable(leech main.cpp)
target_link_libraries(leech PRIVATE leech_core)
