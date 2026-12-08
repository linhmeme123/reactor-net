cmake_minimum_required(VERSION 3.16)
project(ReactorNet VERSION 0.3.0 LANGUAGES CXX)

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

# Milestone 2/3 - Non-blocking Reactor Protocol Server

add_executable(reactor-net-epoll
    src/reactor_main.cpp
    src/reactor_server.cpp
    src/connection.cpp
    src/protocol.cpp
    src/message_handler.cpp
    src/net_utils.cpp
)

target_include_directories(reactor-net-epoll PRIVATE include)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME reactor_integration
         COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_reactor.py
                 $<TARGET_FILE:reactor-net-epoll> $<TARGET_FILE:protocol_client>)
set_tests_properties(reactor_integration PROPERTIES TIMEOUT 60)

add_executable(test_protocol
    tests/test_protocol.cpp
    src/protocol.cpp
)

target_include_directories(test_protocol PRIVATE include)

add_test(
    NAME protocol_unit
    COMMAND test_protocol
)

add_executable(protocol_client
    client/protocol_client.cpp src/protocol.cpp src/net_utils.cpp)
target_include_directories(protocol_client PRIVATE include)

add_executable(test_message_handler
    tests/test_message_handler.cpp src/message_handler.cpp)
target_include_directories(test_message_handler PRIVATE include)
add_test(NAME message_handler_unit COMMAND test_message_handler)

add_executable(test_connection_protocol
    tests/test_connection_protocol.cpp src/connection.cpp
    src/message_handler.cpp src/protocol.cpp src/net_utils.cpp)
target_include_directories(test_connection_protocol PRIVATE include)
add_test(NAME connection_protocol_unit COMMAND test_connection_protocol)

add_test(NAME protocol_client_integration
         COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_protocol_client.py
                 $<TARGET_FILE:protocol_client>)
set_tests_properties(protocol_client_integration PROPERTIES TIMEOUT 45)

find_package(Threads REQUIRED)

add_executable(test_thread_pool
    tests/test_thread_pool.cpp
    src/thread_pool.cpp
)

target_include_directories(
    test_thread_pool PRIVATE include
)

target_link_libraries(
    test_thread_pool PRIVATE Threads::Threads
)

add_test(
    NAME thread_pool_unit
    COMMAND test_thread_pool
)

add_executable(test_completion_queue
    tests/test_completion_queue.cpp
    src/completion_queue.cpp
)

target_include_directories(
    test_completion_queue PRIVATE include
)

target_link_libraries(
    test_completion_queue PRIVATE Threads::Threads
)

add_test(
    NAME completion_queue_unit
    COMMAND test_completion_queue
)