add_library(karo_backtest_core STATIC
    data/loader.cpp
    fx/data/loader.cpp
    fx/feed/feed.cpp
    fx/engine/accountant.cpp
    fx/engine/simulator.cpp
    fx/strategy/strategy.cpp
    fx/exec/execution.cpp
    feed/feed.cpp
    exec/execution.cpp
    strategy/strategy.cpp
    engine/simulator.cpp
    engine/matching.cpp
    engine/accountant.cpp
    engine/latency.cpp
    engine/queue.cpp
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
