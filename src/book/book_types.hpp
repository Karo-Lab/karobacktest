#include <cstdint>
#include <string>
enum class OrderBookType : uint8_t {
    L2 = 0,
    L3 = 1
};

enum class OrderBookSide: uint8_t {
    BID = 0,
    ASK = 1
};

enum class OrderStatus: uint8_t {
    PENDING = 0,
    OPEN = 1,
    FILLED = 2,
    PARTIAL = 3,
    CANCELLED = 4
};

enum class OrderFilledType: uint8_t {
    TAKER = 0,
    MAKER = 1
};

struct OrderMeta {
    std::string client_id;
    std::string token_id;
};
