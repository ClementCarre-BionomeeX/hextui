add_executable(hextui_tests
  test_main.cpp
  test_utils.cpp
  test_buffer.cpp
  test_buffer_search.cpp
  test_search.cpp
  test_inspect.cpp
  test_inspect_extra.cpp
  test_keymap.cpp
  test_magic.cpp
  test_export.cpp
  test_excmd.cpp
  test_cli.cpp
  test_lineedit.cpp
  test_history.cpp
  test_complete.cpp
  test_regexp.cpp
  test_config.cpp
  test_snapshot.cpp
  test_picture.cpp
  test_mapping.cpp
  test_backends.cpp
  test_helppages.cpp
  test_digest_check.cpp
  test_hash.cpp
  test_marks.cpp
  test_diff.cpp
  test_minimap.cpp
  test_structure.cpp
  test_yaml.cpp
  test_ksy.cpp
  test_sidecar.cpp
  test_verify.cpp
  test_large.cpp
)

target_link_libraries(hextui_tests PRIVATE hextui_core)
target_compile_options(hextui_tests PRIVATE
  $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>:-Wall;-Wextra>
  $<$<CXX_COMPILER_ID:MSVC>:/W4>
)

add_test(NAME hextui_tests COMMAND hextui_tests)
