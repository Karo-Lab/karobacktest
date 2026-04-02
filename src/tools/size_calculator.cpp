#include "engine/matching.hpp"
#include <iostream>
int main() {
    MarketEvent m;
    auto size = sizeof(m);
    
    std::cout << size << '\n';
    std::cout << alignof(MarketEvent) << '\n';
    return 0;
}