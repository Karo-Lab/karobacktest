add_executable(loader_tests
    data/loader_test.cpp
)

karo_configure_target(loader_tests)
target_link_libraries(loader_tests PRIVATE karo_backtest_core)
add_test(NAME loader_tests COMMAND loader_tests)

add_executable(fx_loader_tests
    fx/fx_loader_tests.cpp
)

karo_configure_target(fx_loader_tests)
target_link_libraries(fx_loader_tests PRIVATE karo_backtest_core)
add_test(NAME fx_loader_tests COMMAND fx_loader_tests)

add_executable(fx_feed_tests
    fx/fx_feed_tests.cpp
)

karo_configure_target(fx_feed_tests)
target_link_libraries(fx_feed_tests PRIVATE karo_backtest_core)
add_test(NAME fx_feed_tests COMMAND fx_feed_tests)

add_executable(fx_types_header_self_contained_test
    fx/fx_types_header_self_contained_test.cpp
)

karo_configure_target(fx_types_header_self_contained_test)
add_test(NAME fx_types_header_self_contained_test COMMAND fx_types_header_self_contained_test)

add_executable(fx_accountant_tests
    fx/fx_accountant_tests.cpp
)

karo_configure_target(fx_accountant_tests)
target_link_libraries(fx_accountant_tests PRIVATE karo_backtest_core)
add_test(NAME fx_accountant_tests COMMAND fx_accountant_tests)

add_executable(fx_strategy_tests
    fx/fx_strategy_tests.cpp
)

karo_configure_target(fx_strategy_tests)
target_link_libraries(fx_strategy_tests PRIVATE karo_backtest_core)
add_test(NAME fx_strategy_tests COMMAND fx_strategy_tests)

add_executable(fx_simulator_tests
    fx/fx_simulator_tests.cpp
)

karo_configure_target(fx_simulator_tests)
target_link_libraries(fx_simulator_tests PRIVATE karo_backtest_core)
add_test(NAME fx_simulator_tests COMMAND fx_simulator_tests)

add_executable(fx_execution_tests
    fx/fx_execution_tests.cpp
)

karo_configure_target(fx_execution_tests)
target_link_libraries(fx_execution_tests PRIVATE karo_backtest_core)
add_test(NAME fx_execution_tests COMMAND fx_execution_tests)

add_executable(feed_tests
    feed/feed_tests.cpp
)

karo_configure_target(feed_tests)
target_link_libraries(feed_tests PRIVATE karo_backtest_core)
add_test(NAME feed_tests COMMAND feed_tests)

add_executable(spsc_test
    util/spsc_test.cpp
    ${PROJECT_SOURCE_DIR}/src/util/util.cpp
)

karo_configure_target(spsc_test)
add_test(NAME spsc_test COMMAND spsc_test)

add_executable(mpsc_tests
    util/mpsc_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/util/util.cpp
)

karo_configure_target(mpsc_tests)
add_test(NAME mpsc_tests COMMAND mpsc_tests)

add_executable(mmap_tests
    util/mmap_tests.cpp
)

karo_configure_target(mmap_tests)
add_test(NAME mmap_tests COMMAND mmap_tests)

add_executable(types_header_self_contained_test
    types/types_header_self_contained_test.cpp
)

karo_configure_target(types_header_self_contained_test)
add_test(NAME types_header_self_contained_test COMMAND types_header_self_contained_test)

add_executable(matching_header_self_contained_test
    engine/matching_header_self_contained_test.cpp
)

karo_configure_target(matching_header_self_contained_test)
add_test(NAME matching_header_self_contained_test COMMAND matching_header_self_contained_test)

add_executable(simulator_tests
    engine/simulator_tests.cpp
)

karo_configure_target(simulator_tests)
target_link_libraries(simulator_tests PRIVATE karo_backtest_core)
add_test(NAME simulator_tests COMMAND simulator_tests)

add_executable(execution_factory_test
    exec/execution_factory_test.cpp
)

karo_configure_target(execution_factory_test)
target_link_libraries(execution_factory_test PRIVATE karo_backtest_core)
add_test(NAME execution_factory_test COMMAND execution_factory_test)

add_executable(execution_tests
    exec/execution_tests.cpp
)

karo_configure_target(execution_tests)
target_link_libraries(execution_tests PRIVATE karo_backtest_core)
add_test(NAME execution_tests COMMAND execution_tests)
