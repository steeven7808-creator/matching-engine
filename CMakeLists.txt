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

add_executable(engine_tests tests/smoke_test.cpp)
target_include_directories(engine_tests PRIVATE include)
target_compile_options(engine_tests PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(engine_tests PRIVATE GTest::gtest_main Threads::Threads)
gtest_discover_tests(engine_tests)
