
cmake_minimum_required(VERSION 3.16)
project(ReactorNet VERSION 0.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

set(REACTORNET_SANITIZER "" CACHE STRING "address, undefined, thread, or empty")
if(REACTORNET_SANITIZER)
    if(NOT REACTORNET_SANITIZER MATCHES "^(address|undefined|thread)$")
        message(FATAL_ERROR "Select exactly one sanitizer: address, undefined, thread")
    endif()
    add_compile_options(-fsanitize=${REACTORNET_SANITIZER} -fno-omit-frame-pointer -g -fno-sanitize-recover=all)
    add_link_options(-fsanitize=${REACTORNET_SANITIZER})
endif()
find_package(Threads REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# ==================== Core Library ====================

add_library(rnp_core STATIC
    src/protocol.cpp src/message_handler.cpp src/net_utils.cpp
    src/server_config.cpp src/server_metrics.cpp
)
target_include_directories(rnp_core PUBLIC include)

add_library(reactor_core STATIC
    src/reactor_server.cpp src/connection.cpp src/thread_pool.cpp src/completion_queue.cpp
)

target_include_directories(reactor_core PUBLIC include)
target_link_libraries(reactor_core PUBLIC rnp_core Threads::Threads)

# ==================== Helper ====================

function(add_reactor_executable target source)
    add_executable(${target} ${source})
    target_link_libraries(${target} PRIVATE reactor_core)
endfunction()

# ==================== Server ====================

# Default server: đa luồng (ThreadPool) + non-blocking (epoll).
add_reactor_executable(reactor-net src/main.cpp)
# Compatibility target for the current default; shared modules are compiled once.
add_executable(reactor-net-epoll src/main.cpp)
target_link_libraries(reactor-net-epoll PRIVATE reactor_core)
add_reactor_executable(reactor-net-single src/main.cpp)
target_compile_definitions(reactor-net-single PRIVATE REACTORNET_SINGLE)
add_executable(reactor-net-blocking src/blocking_rnp_main.cpp)
target_link_libraries(reactor-net-blocking PRIVATE rnp_core)
add_executable(reactor-net-raw-echo src/blocking_echo_main.cpp)
target_link_libraries(reactor-net-raw-echo PRIVATE rnp_core)
add_library(benchmark_core STATIC benchmark/benchmark_config.cpp benchmark/benchmark_metrics.cpp)
target_include_directories(benchmark_core PUBLIC benchmark)
add_executable(benchmark_client benchmark/benchmark_client.cpp)
target_link_libraries(benchmark_client PRIVATE benchmark_core rnp_core)

# ==================== Clients ====================

add_reactor_executable(echo_client client/echo_client.cpp)
add_reactor_executable(protocol_client client/protocol_client.cpp)

# ==================== Unit Tests ====================

enable_testing()

function(add_reactor_test target source test_name)
    add_reactor_executable(${target} ${source})
    target_compile_options(${target} PRIVATE -UNDEBUG)
    add_test(NAME ${test_name} COMMAND ${target})
endfunction()

add_reactor_test(test_protocol
    tests/test_protocol.cpp protocol_unit)

add_reactor_test(test_message_handler
    tests/test_message_handler.cpp message_handler_unit)

add_reactor_test(test_connection_protocol
    tests/test_connection_protocol.cpp connection_protocol_unit)

add_reactor_test(test_thread_pool
    tests/test_thread_pool.cpp thread_pool_unit)

add_reactor_test(test_completion_queue
    tests/test_completion_queue.cpp completion_queue_unit)

# ==================== Integration Tests ====================

add_test(
    NAME reactor_integration
    COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_SOURCE_DIR}/tests/test_reactor.py
            $<TARGET_FILE:reactor-net>
            $<TARGET_FILE:protocol_client>
)

add_test(
    NAME protocol_client_integration
    COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_SOURCE_DIR}/tests/test_protocol_client.py
            $<TARGET_FILE:protocol_client>
)

set_tests_properties(reactor_integration PROPERTIES TIMEOUT 60)
set_tests_properties(protocol_client_integration PROPERTIES TIMEOUT 45)

# Milestone 5 tests (Release assertions intentionally enabled).
add_executable(test_benchmark_units tests/test_benchmark_units.cpp)
target_link_libraries(test_benchmark_units PRIVATE benchmark_core rnp_core)
target_compile_options(test_benchmark_units PRIVATE -UNDEBUG)
add_test(NAME benchmark_client_unit COMMAND test_benchmark_units)
add_test(NAME benchmark_client_integration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_benchmark_client.py
            $<TARGET_FILE:benchmark_client>)
add_test(NAME baseline_integration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_milestone5_baselines.py
            $<TARGET_FILE:reactor-net-blocking> $<TARGET_FILE:reactor-net-single>
            $<TARGET_FILE:reactor-net-epoll> $<TARGET_FILE:benchmark_client>)
add_test(NAME reactor_reliability
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_milestone5_reliability.py
            $<TARGET_FILE:reactor-net>)
set_tests_properties(benchmark_client_integration baseline_integration reactor_reliability
    PROPERTIES TIMEOUT 180)
add_test(NAME benchmark_pipeline_unit
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_benchmark_pipeline.py)
