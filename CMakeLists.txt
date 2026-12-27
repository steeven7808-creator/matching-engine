cmake_minimum_required(VERSION 3.22)
project(matching_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SANITIZE "" CACHE STRING "address,undefined or thread")
if(SANITIZE)
  add_compile_options(-fsanitize=${SANITIZE} -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=${SANITIZE})
endif()

include(FetchContent)
FetchContent_Declare(googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.15.2)
FetchContent_MakeAvailable(googletest)

find_package(Threads REQUIRED)
enable_testing()
include(GoogleTest)

add_library(engine src/order_book.cpp src/matching_engine.cpp)
target_include_directories(engine PUBLIC include)
target_compile_options(engine PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(engine PUBLIC Threads::Threads)

add_executable(engine_tests
  tests/order_book_test.cpp
  tests/concurrency_test.cpp)
target_compile_options(engine_tests PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(engine_tests PRIVATE engine GTest::gtest_main)
gtest_discover_tests(engine_tests)

add_executable(engine_bench bench/bench.cpp)
target_compile_options(engine_bench PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(engine_bench PRIVATE engine)
