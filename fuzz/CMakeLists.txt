# Fuzz targets. Off by default and never part of a normal build.
#
# They build two ways. With clang they are real libFuzzer binaries. With
# anything else they link a small corpus-and-mutate driver instead, so the
# targets still compile, still run, and can still replay a reproducer on a
# machine without clang -- and so CI exercises them on every push rather than
# on whichever machine happened to have the right compiler.

include(CheckCXXSourceCompiles)

set(CMAKE_REQUIRED_FLAGS "-fsanitize=fuzzer")
check_cxx_source_compiles(
  "#include <cstdint>\n#include <cstddef>\nextern \"C\" int LLVMFuzzerTestOneInput(const uint8_t*, size_t){return 0;}"
  HEXTUI_HAVE_LIBFUZZER)
unset(CMAKE_REQUIRED_FLAGS)

# The sanitizers are the point: a fuzzer without one only finds the crashes
# that were going to happen anyway.
set(HEXTUI_FUZZ_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer -g)

if(HEXTUI_HAVE_LIBFUZZER)
  message(STATUS "hextui: building fuzz targets with libFuzzer")
  list(APPEND HEXTUI_FUZZ_FLAGS -fsanitize=fuzzer)
else()
  message(STATUS
    "hextui: no libFuzzer here, building fuzz targets with the standalone "
    "driver (use clang for coverage-guided fuzzing)")
endif()

foreach(target structure ksy regexp text)
  set(sources fuzz_${target}.cpp)
  if(NOT HEXTUI_HAVE_LIBFUZZER)
    list(APPEND sources standalone_main.cpp)
  endif()

  add_executable(fuzz_${target} ${sources})
  target_link_libraries(fuzz_${target} PRIVATE hextui_core)
  target_include_directories(fuzz_${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(fuzz_${target} PRIVATE ${HEXTUI_FUZZ_FLAGS})
  target_link_options(fuzz_${target} PRIVATE ${HEXTUI_FUZZ_FLAGS})
endforeach()

# A short run over the seed corpus, so `ctest` in a fuzz build is a smoke test
# rather than nothing. The real fuzzing is a long run, started by hand.
if(HEXTUI_BUILD_TESTS AND NOT HEXTUI_HAVE_LIBFUZZER)
  foreach(target structure ksy regexp text)
    add_test(NAME fuzz_${target}_smoke
             COMMAND fuzz_${target} ${CMAKE_CURRENT_SOURCE_DIR}/corpus/${target}
                     -runs=2000)
  endforeach()
endif()
