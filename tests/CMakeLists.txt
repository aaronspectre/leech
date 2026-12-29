# One executable per file: leech_test(foo) builds foo.cpp and registers test "foo".
function(leech_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE common)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

leech_test(protocol_test)
leech_test(control_test)
leech_test(reassembler_test)

# Decodes and draws a clip of known colours on the real GPU. Skipped where the
# GPU, its driver or FFmpeg's encoder cannot do it.
find_program(FFMPEG ffmpeg)
if(FFMPEG)
  add_executable(render_test render_test.cpp)
  target_link_libraries(render_test PRIVATE leech_core clip)
  foreach(depth 8 10)
    set(clip ${CMAKE_CURRENT_BINARY_DIR}/bars_${depth}.ivf)
    add_test(NAME make_bars_${depth}
      COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/make_bars.sh ${FFMPEG} ${depth} ${clip})
    set_tests_properties(make_bars_${depth} PROPERTIES
      FIXTURES_SETUP bars_${depth} SKIP_RETURN_CODE 77)
    add_test(NAME render_test_${depth} COMMAND render_test ${clip})
    set_tests_properties(render_test_${depth} PROPERTIES
      FIXTURES_REQUIRED bars_${depth} SKIP_RETURN_CODE 77
      ENVIRONMENT "SDL_VIDEODRIVER=offscreen")
  endforeach()
endif()
