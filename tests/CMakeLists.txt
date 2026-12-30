# No network or display is needed
foreach(name test_server test_client)
  add_executable(${name} ${name}.cpp)
  target_compile_options(${name} PRIVATE -Wall -Wextra -Wno-unused-parameter)
  target_link_libraries(${name} PRIVATE TinyVNC)
endforeach()

# the cases are independent: ctest -j runs them at the same time
foreach(case encodings rects area auth input clients resize pixels source log)
  add_test(NAME server_${case} COMMAND test_server)
  set_tests_properties(server_${case} PROPERTIES
    TIMEOUT 60 ENVIRONMENT "TVNC_TEST=${case}")
endforeach()
foreach(case picture resize input login raw invalid log)
  add_test(NAME client_${case} COMMAND test_client)
  set_tests_properties(client_${case} PROPERTIES
    TIMEOUT 60 ENVIRONMENT "TVNC_TEST=${case}")
endforeach()
