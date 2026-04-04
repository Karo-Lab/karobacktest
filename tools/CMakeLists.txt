add_executable(dump_market_event_bucket
    dump_market_event_bucket.cpp
)

karo_configure_target(dump_market_event_bucket)
target_link_libraries(dump_market_event_bucket PRIVATE karo_backtest_core)

add_executable(size_calculator
    size_calculator.cpp
)

karo_configure_target(size_calculator)
