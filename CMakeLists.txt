cmake_minimum_required(VERSION 3.20)

project(karo_backtest VERSION 0.1.0 LANGUAGES CXX)

add_library(project_options INTERFACE)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

enable_testing()

find_package(cpr CONFIG REQUIRED)

find_package(nlohmann_json CONFIG REQUIRED)

add_executable(karo_backtest
    src/main.cpp
    src/data/loader.cpp
    src/feed/feed.cpp
    src/exec/execution.cpp
    src/strategy/strategy.cpp
    src/engine/simulator.cpp
    src/engine/matching.cpp
    src/engine/accountant.cpp
    src/engine/latency.cpp
    src/engine/queue.cpp
)

target_include_directories(karo_backtest
    PRIVATE
        src
)

target_link_libraries(karo_backtest 
    PRIVATE 
        cpr::cpr
        nlohmann_json::nlohmann_json 
)

add_executable(loader_tests
    tests/data/loader_test.cpp
    src/data/loader.cpp
)

target_include_directories(loader_tests
    PRIVATE
        src
)

target_link_libraries(loader_tests
    PRIVATE
        cpr::cpr
        nlohmann_json::nlohmann_json
)

add_executable(feed_tests
    tests/feed/feed_tests.cpp
    src/feed/feed.cpp
    src/data/loader.cpp
)

target_include_directories(feed_tests
    PRIVATE
        src
)

target_link_libraries(feed_tests
    PRIVATE
        cpr::cpr
        nlohmann_json::nlohmann_json
)

add_test(NAME feed_tests COMMAND feed_tests)

add_executable(dump_market_event_bucket
    src/tools/dump_market_event_bucket.cpp
    src/data/loader.cpp
)

target_include_directories(dump_market_event_bucket
    PRIVATE
        src
)

target_link_libraries(dump_market_event_bucket
    PRIVATE
        cpr::cpr
        nlohmann_json::nlohmann_json
)

add_executable(size_calculator
    src/tools/size_calculator.cpp
)

target_include_directories(size_calculator
    PRIVATE
        src
)

add_test(NAME loader_tests COMMAND loader_tests)

add_executable(spsc_test
    tests/util/spsc_test.cpp
    src/util/util.cpp
)

target_include_directories(spsc_test
    PRIVATE
        src
)

add_test(NAME spsc_test COMMAND spsc_test)

add_executable(mpsc_tests
    tests/util/mpsc_tests.cpp
    src/util/util.cpp
)

target_include_directories(mpsc_tests
    PRIVATE
        src
)

add_test(NAME mpsc_tests COMMAND mpsc_tests)

add_executable(mmap_tests
    tests/util/mmap_tests.cpp
)

target_include_directories(mmap_tests
    PRIVATE
        src
)

add_test(NAME mmap_tests COMMAND mmap_tests)

add_executable(types_header_self_contained_test
    tests/types/types_header_self_contained_test.cpp
)

target_include_directories(types_header_self_contained_test
    PRIVATE
        src
)

add_test(NAME types_header_self_contained_test COMMAND types_header_self_contained_test)

add_executable(matching_header_self_contained_test
    tests/engine/matching_header_self_contained_test.cpp
)

target_include_directories(matching_header_self_contained_test
    PRIVATE
        src
)

add_test(NAME matching_header_self_contained_test COMMAND matching_header_self_contained_test)

add_executable(simulator_tests
    tests/engine/simulator_tests.cpp
    src/engine/simulator.cpp
    src/engine/matching.cpp
    src/engine/accountant.cpp
    src/engine/latency.cpp
    src/engine/queue.cpp
    src/feed/feed.cpp
    src/data/loader.cpp
)

target_include_directories(simulator_tests
    PRIVATE
        src
)

target_link_libraries(simulator_tests
    PRIVATE
        cpr::cpr
        nlohmann_json::nlohmann_json
)

add_test(NAME simulator_tests COMMAND simulator_tests)

add_executable(execution_factory_test
    tests/exec/execution_factory_test.cpp
    src/exec/execution.cpp
    src/engine/simulator.cpp
    src/engine/matching.cpp
    src/engine/accountant.cpp
    src/engine/latency.cpp
    src/feed/feed.cpp
    src/data/loader.cpp
    src/engine/queue.cpp
)

target_include_directories(execution_factory_test
    PRIVATE
        src
)

add_test(NAME execution_factory_test COMMAND execution_factory_test)

target_link_libraries(execution_factory_test
    PRIVATE
        cpr::cpr
        nlohmann_json::nlohmann_json
)

add_executable(execution_tests
    tests/exec/execution_tests.cpp
    src/exec/execution.cpp
    src/strategy/strategy.cpp
    src/engine/simulator.cpp
    src/engine/matching.cpp
    src/engine/accountant.cpp
    src/engine/latency.cpp
    src/feed/feed.cpp
    src/data/loader.cpp
    src/engine/queue.cpp
)

target_include_directories(execution_tests
    PRIVATE
        src
)

target_link_libraries(execution_tests
    PRIVATE
        cpr::cpr
        nlohmann_json::nlohmann_json
)

add_test(NAME execution_tests COMMAND execution_tests)

target_compile_options(project_options INTERFACE
    -Wall
    -Wextra
    -Wpedantic

    -Wshadow
    -Wconversion
    -Wsign-conversion
    -Wnull-dereference
    -Wdouble-promotion
    -Wformat=2
    -Wimplicit-fallthrough
    -Wcast-align
    -Wundef

    -Wpadded
)

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_options(project_options INTERFACE
        -fsanitize=address,undefined
        -fno-omit-frame-pointer
    )
    target_link_options(project_options INTERFACE
        -fsanitize=address,undefined
    )
endif()

target_link_libraries(karo_backtest PRIVATE project_options)
target_link_libraries(loader_tests PRIVATE project_options)
target_link_libraries(feed_tests PRIVATE project_options)
target_link_libraries(dump_market_event_bucket PRIVATE project_options)
target_link_libraries(size_calculator PRIVATE project_options)
target_link_libraries(spsc_test PRIVATE project_options)
target_link_libraries(mpsc_tests PRIVATE project_options)
target_link_libraries(mmap_tests PRIVATE project_options)
target_link_libraries(types_header_self_contained_test PRIVATE project_options)
target_link_libraries(matching_header_self_contained_test PRIVATE project_options)
target_link_libraries(simulator_tests PRIVATE project_options)
target_link_libraries(execution_factory_test PRIVATE project_options)
target_link_libraries(execution_tests PRIVATE project_options)
