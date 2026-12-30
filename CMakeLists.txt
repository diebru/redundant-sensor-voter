cmake_minimum_required(VERSION 3.22)
project(redundant_sensor_voter VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(RSV_WERROR "Treat warnings as errors" OFF)
set(RSV_SANITIZE "" CACHE STRING "Sanitizers to enable, e.g. 'address,undefined' or 'thread'")

find_package(Threads REQUIRED)

add_library(rsv STATIC
  src/app_support.cpp
  src/fault_model.cpp
  src/message_queue.cpp
  src/monitor.cpp
  src/periodic_task.cpp
  src/rate_monotonic.cpp
  src/shared_memory.cpp)
target_include_directories(rsv PUBLIC include)
target_link_libraries(rsv PUBLIC Threads::Threads rt)
target_compile_options(rsv PUBLIC -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
if(RSV_WERROR)
  target_compile_options(rsv PUBLIC -Werror)
endif()
if(RSV_SANITIZE)
  target_compile_options(rsv PUBLIC -fsanitize=${RSV_SANITIZE} -fno-omit-frame-pointer -g)
  target_link_options(rsv PUBLIC -fsanitize=${RSV_SANITIZE})
  if(RSV_SANITIZE MATCHES "thread" AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC warns that fences are not modelled; the data they protect is atomic, so TSan stays sound.
    target_compile_options(rsv PUBLIC -Wno-tsan)
  endif()
endif()

foreach(app sensor voter monitor)
  add_executable(rsv-${app} apps/${app}_main.cpp)
  target_link_libraries(rsv-${app} PRIVATE rsv)
endforeach()

include(CTest)
if(BUILD_TESTING)
  find_package(GTest QUIET)
  if(NOT GTest_FOUND)
    include(FetchContent)
    FetchContent_Declare(googletest
      URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz)
    FetchContent_MakeAvailable(googletest)
  endif()
  include(GoogleTest)
  add_executable(rsv-tests
    tests/fault_masking_test.cpp
    tests/ipc_test.cpp
    tests/majority_test.cpp
    tests/monitor_test.cpp
    tests/periodic_task_test.cpp
    tests/scheduling_test.cpp
    tests/voting_channel_test.cpp)
  target_link_libraries(rsv-tests PRIVATE rsv GTest::gtest GTest::gtest_main)
  gtest_discover_tests(rsv-tests)

  add_test(NAME end_to_end
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/scripts/end_to_end.sh $<TARGET_FILE_DIR:rsv-voter>)
endif()
