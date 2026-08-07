cmake_minimum_required(VERSION 3.16)
project(hextui VERSION 0.4.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_CXX_EXTENSIONS OFF)

# Default to a Release build so a plain `cmake -S . -B build` is not unoptimized.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Threads REQUIRED)

include(FetchContent)

# Fetch and include FTXUI
FetchContent_Declare(
  ftxui
  GIT_REPOSITORY https://github.com/ArthurSonzogni/ftxui.git
  GIT_TAG v7.0.3
)

FetchContent_Declare(
  utf8cpp
  GIT_REPOSITORY https://github.com/nemtrif/utfcpp.git
  GIT_TAG        v4.1.1
)

FetchContent_MakeAvailable(utf8cpp)

FetchContent_MakeAvailable(ftxui)

# Core logic, shared between the executable and the tests.
add_library(hextui_core STATIC
  src/buffer.cpp
  src/clipboard.cpp
  src/diff.cpp
  src/entropy.cpp
  src/excmd.cpp
  src/export.cpp
  src/hash.cpp
  src/hex_model.cpp
  src/hex_controller.cpp
  src/hex_view.cpp
  src/inspect.cpp
  src/keymap.cpp
  src/magic.cpp
  src/marks.cpp
  src/minimap.cpp
  src/search.cpp
  src/structure.cpp
  src/utils.cpp
)

target_include_directories(hextui_core
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
  PUBLIC ${utf8cpp_SOURCE_DIR}/source
)
target_link_libraries(hextui_core
  PUBLIC ftxui::screen ftxui::dom ftxui::component Threads::Threads
)
# Single source of truth for the version: the project() call above.
target_compile_definitions(hextui_core PUBLIC HEXTUI_VERSION="${PROJECT_VERSION}")
target_compile_options(hextui_core PRIVATE
  $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>:-Wall;-Wextra>
  $<$<CXX_COMPILER_ID:MSVC>:/W4>
)

add_executable(hextui src/main.cpp)
target_link_libraries(hextui PRIVATE hextui_core)
target_compile_options(hextui PRIVATE
  $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>:-Wall;-Wextra>
  $<$<CXX_COMPILER_ID:MSVC>:/W4>
)

install(TARGETS hextui DESTINATION bin)

option(HEXTUI_BUILD_TESTS "Build the hextui test suite" ON)
if(HEXTUI_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
