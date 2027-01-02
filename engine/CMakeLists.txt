cmake_minimum_required(VERSION 3.20)

project(hft_library_engine
  VERSION 0.1.0
  LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
find_package(GTest REQUIRED)

add_library(library_engine_core STATIC
  src/thread_pool.cpp
  src/sharded_store.cpp
)
target_include_directories(library_engine_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_compile_options(library_engine_core
  PRIVATE
    -Wall -Wextra -Wpedantic
)
target_link_libraries(library_engine_core
  PUBLIC
    Threads::Threads
)

add_executable(library_engine
  src/main.cpp
)
target_link_libraries(library_engine
  PRIVATE
    library_engine_core
)

enable_testing()

include(GoogleTest)

add_executable(engine_tests
  tests/thread_pool_test.cpp
  tests/sharded_store_test.cpp
)
target_link_libraries(engine_tests
  PRIVATE
    library_engine_core
    GTest::gtest_main
)
gtest_discover_tests(engine_tests)
