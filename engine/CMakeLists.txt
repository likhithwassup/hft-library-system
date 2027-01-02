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

add_library(library_engine_core INTERFACE)
target_include_directories(library_engine_core
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_compile_options(library_engine_core
  INTERFACE
    -Wall -Wextra -Wpedantic
)

add_executable(library_engine
  src/main.cpp
)
target_link_libraries(library_engine
  PRIVATE
    library_engine_core
    Threads::Threads
)

enable_testing()
