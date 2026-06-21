#pragma once
#include <array>
#include <limits>
#include <unordered_map>
#include <types/types.h>
#include <types/bitset.h>
#include <orderbook/order.h>

namespace orderbook {

static constexpr uint32_t     max_price_level = 4096;
static constexpr types::Price tick_size       = 100;   

struct PriceLevel {
    types::Price    price;
    types::Quantity total_qty;
    uint32_t        order_count;
    Order*          head;
    Order*          tail;
};

static constexpr uint32_t empty_idx = std::numeric_limits<uint32_t>::max();

struct PriceLevelIndex {
    std::array<PriceLevel, max_price_level> levels{};
    PriceLevelBitSet occupancy{};                 // mirrors which levels hold >=1 order
    types::Price base_price{0};
    uint32_t     best_idx{empty_idx};             // empty_idx when this side is empty
    bool         is_bid{false};                   // chooses scan direction for best

    uint32_t priceToIndex(types::Price price) const
    {
        return static_cast<uint32_t>((price - base_price) / tick_size);
    }

    types::Price indexToPrice(uint32_t idx) const
    {
        return base_price + static_cast<types::Price>(idx) * tick_size;
    }

    PriceLevel& bestLevel() { return levels[best_idx]; }

    // Recompute best from the bitset: highest set bit for bids, lowest for asks.
    void recomputeBest()
    {
        best_idx = is_bid ? occupancy.findLastSetBit() : occupancy.findFirstSetBit();
    }

    // Call when a level transitions empty -> occupied (first order lands there).
    void onLevelOccupied(uint32_t idx)
    {
        occupancy.setBit(idx);
        if (best_idx == empty_idx) {
            best_idx = idx;
        } else if (is_bid ? (idx > best_idx) : (idx < best_idx)) {
            best_idx = idx;
        }
    }

    // Call when a level transitions occupied -> empty (last order leaves).
    void onLevelEmptied(uint32_t idx)
    {
        occupancy.clearBit(idx);
        if (idx == best_idx) {
            recomputeBest();
        }
    }
};

struct OrderBook {
    types::InstrumentId instrument_id{};
    types::Price        last_traded_price{}; //added this so we don't have to look for last traded price in the array
    PriceLevelIndex     bids;
    PriceLevelIndex     asks;
    OrderPool           order_pool;

    OrderBook()
    {
        bids.is_bid = true;   // best = highest populated price (findLastSetBit)
        asks.is_bid = false;  // best = lowest  populated price (findFirstSetBit)
    }
};

struct MarketExchange {
    std::unordered_map<types::InstrumentId, OrderBook*> orderbooks;

    OrderBook* getOrderBook(types::InstrumentId id)
    {
        auto it = orderbooks.find(id);
        return it != orderbooks.end() ? it->second : nullptr;
    }

    // added the below method cause idk if we are going to pre fill the orderbooks with tickers or not

    OrderBook& getOrCreateOrderBook(types::InstrumentId id)
    {
        auto res = orderbooks.emplace(id, new OrderBook{});
        if (res.second) res.first->second->instrument_id = id;        
        return *(res.first->second);
        
    }

    // exchange destructor
    ~MarketExchange() 
    {
        for (auto& pair : orderbooks) {
            delete pair.second; 
        }
    }
};

} 