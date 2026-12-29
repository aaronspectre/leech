# One executable per file: leech_test(foo) builds foo.cpp and registers test "foo".
function(leech_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE common)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

leech_test(protocol_test)
leech_test(control_test)
leech_test(reassembler_test)
