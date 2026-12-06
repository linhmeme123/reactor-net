cmake_minimum_required(VERSION 3.16)
project(ReactorNet VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

# Milestone 1: blocking TCP echo server
add_executable(reactor-net src/main.cpp src/net_utils.cpp)
target_include_directories(reactor-net PRIVATE include)

# Milestone 1: blocking TCP echo client
add_executable(echo_client client/echo_client.cpp src/net_utils.cpp)
target_include_directories(echo_client PRIVATE include)

# Kiểm thử tích hợp: ctest --test-dir build --output-on-failure
enable_testing()
add_test(NAME echo_integration
         COMMAND ${CMAKE_SOURCE_DIR}/tests/test_echo.sh ${CMAKE_BINARY_DIR})

# Milestone 2 - Non-blocking Reactor Server

add_executable(reactor-net-epoll
    src/reactor_main.cpp
    src/reactor_server.cpp
    src/connection.cpp
    src/net_utils.cpp
)

target_include_directories(reactor-net-epoll PRIVATE include)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME reactor_integration
         COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_reactor.py
                 $<TARGET_FILE:reactor-net-epoll>)
set_tests_properties(reactor_integration PROPERTIES TIMEOUT 45)

# Milestone 3: Protocol unit tests
add_executable(test_protocol
    tests/test_protocol.cpp
    src/protocol.cpp
)

target_include_directories(test_protocol PRIVATE include)

add_test(
    NAME protocol_unit
    COMMAND test_protocol
)