add_executable(hextui_tests
  test_main.cpp
  test_utils.cpp
  test_buffer.cpp
  test_buffer_search.cpp
  test_search.cpp
  test_inspect.cpp
  test_keymap.cpp
)

target_link_libraries(hextui_tests PRIVATE hextui_core)
target_compile_options(hextui_tests PRIVATE
  $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>:-Wall;-Wextra>
  $<$<CXX_COMPILER_ID:MSVC>:/W4>
)

add_test(NAME hextui_tests COMMAND hextui_tests)
