add_library(karo_backtest_core STATIC
    app/result_print.cpp
    app/runtime.cpp
    engines/polymarket/data/loader.cpp
    engines/fx/data/loader.cpp
    engines/fx/feed/feed.cpp
    engines/fx/engine/accountant.cpp
    engines/fx/engine/simulator.cpp
    strategies/fx/strategy.cpp
    engines/fx/exec/execution.cpp
    engines/polymarket/feed/feed.cpp
    engines/polymarket/exec/execution.cpp
    strategies/polymarket/strategy.cpp
    engines/polymarket/engine/simulator.cpp
    engines/polymarket/engine/matching.cpp
    engines/polymarket/engine/accountant.cpp
    engines/polymarket/engine/latency.cpp
    engines/polymarket/engine/queue.cpp
    util/util.cpp
)

target_include_directories(karo_backtest_core
    PUBLIC
        ${PROJECT_SOURCE_DIR}/src
)

target_link_libraries(karo_backtest_core
    PUBLIC
        cpr::cpr
        nlohmann_json::nlohmann_json
    PRIVATE
        project_options
)

add_executable(karo_backtest
    main.cpp
)

karo_configure_target(karo_backtest)

target_link_libraries(karo_backtest
    PRIVATE
        karo_backtest_core
)
