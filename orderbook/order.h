#pragma once
#include <array>
#include <cstdint>
#include <types/types.h>

namespace orderbook {

enum class OrderStatus : uint8_t {
    ACTIVE          = 0,
    PARTIALLY_FILLED,
    FILLED,
    CANCELLED
};

struct Order {
    // --- 8-BYTE BOUNDARIES ---
    types::OrderId       order_id;
    types::ClientOrderId client_order_id;
    types::Price         price;
    types::TimeStamp     timestamp;
    Order* next = nullptr;
    Order* prev = nullptr;

    // --- 4-BYTE BOUNDARIES ---
    types::Quantity      quantity;
    types::Quantity      remaining_qty;
    types::FirmId        firm_id;

    // --- 1-BYTE BOUNDARIES ---
    types::Side          side;
    types::OrderType     order_type;
    types::TimeInForce   time_in_force;
    types::AloInst       alo_inst;
    OrderStatus          status;
};


static constexpr uint32_t max_orders = 8192;

struct OrderPool {
    std::array<Order,  max_orders> orders;
    std::array<Order*, max_orders> free_stack;
    uint32_t free_top = 0;

    OrderPool()
    {
        for (uint32_t i = 0; i < max_orders; ++i)
            free_stack[i] = &orders[i];
        free_top = max_orders;
    }

    Order* alloc()
    {
        if (free_top == 0) return nullptr;
        Order* o = free_stack[--free_top];
        // Scrub memory clean to avoid messing up list
        o->next = nullptr;
        o->prev = nullptr;
        return o;
    }

    void release(Order* o)
    {
        free_stack[free_top++] = o;
    }
};

}