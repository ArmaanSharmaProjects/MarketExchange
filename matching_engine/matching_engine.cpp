#include "matching_engine.h"
// Orderbook
#include "../orderbook/order.h"
#include "../orderbook/orderbook.h"
// Types
#include "../types/itch.h"
#include "../types/macros.h"
#include "../types/messages.h"
#include "../types/spsc_queue.h"
#include "../types/types.h"

namespace matching_engine {

    // constructor
    MatchingEngine::MatchingEngine(orderbook::MarketExchange& exchange, 
                                   InboundQueue& inbound_q, 
                                   OuchQueue& ouch_q, 
                                   ItchQueue& itch_q)
        : exchange_(exchange),
          inbound_q_(inbound_q),
          ouch_q_(ouch_q),
          itch_q_(itch_q)
    {

    }

    void MatchingEngine::processNewOrder(const network::inbound::NewOrder& msg)
    {
        orderbook::OrderBook* book = exchange_.getOrderBook(msg.instrument_id);

        // General validation checks
        bool is_invalid = (book == nullptr || 
            msg.alo_inst == types::AloInst::INVALID || 
            msg.instrument_id == types::InstrumentId_INVALID || 
            msg.order_type == types::OrderType::INVALID || msg.quantity <= 0 ||
            msg.time_in_force == types::TimeInForce::INVALID ||
            msg.side == types::Side::INVALID
        );

        // Checking price bounds
        if (!is_invalid) {
            if (msg.side == types::Side::BUY) {
                if (msg.price < book->bids.base_price || 
                    book->bids.priceToIndex(msg.price) >= orderbook::max_price_level) {
                    is_invalid = true;
                }
            } else {
                if (msg.price < book->asks.base_price || 
                    book->asks.priceToIndex(msg.price) >= orderbook::max_price_level) {
                    is_invalid = true;
                }
            }
        }

        if (UNLIKELY(is_invalid)) {
            network::outbound::OrderRejected reject;
            reject.client_order_id = msg.client_order_id;
            reject.rejected_order_message_type = types::MsgType::NEW_ORDER;
            sendOuchMessage(reject);
            return;
        }

        // Generating ID and sending Order Accepted message

        types::OrderId internal_order_id = ++next_order_id_;
        types::Quantity remaining_qty = msg.quantity;

        network::outbound::OrderAccepted accept;
        accept.time_stamp      = 0; // HARD CODED FOR NOW UPDATE ONCE WE HAVE TIMING LOGIC
        accept.firm_id         = msg.firm_id;
        accept.instrument_id   = msg.instrument_id;
        accept.order_id        = internal_order_id;
        accept.client_order_id = msg.client_order_id;
        accept.side            = msg.side;
        accept.price           = msg.price;
        accept.quantity        = msg.quantity;
        
        sendOuchMessage(accept);

        // Matching begins below

        // Buy side matching
        if (msg.side == types::Side::BUY){
            while (remaining_qty > 0 && book->asks.best_idx < orderbook::max_price_level){
                types::Price best_ask_price = book->asks.indexToPrice(book->asks.best_idx);

                if (msg.price < best_ask_price) break; // no more quantity to fill at a desirable price

                orderbook::PriceLevel& level = book->asks.levels[book->asks.best_idx];
                orderbook::Order* resting_order = level.head;

                while (resting_order != nullptr && remaining_qty > 0) 
                {
                    types::Quantity fill_qty = std::min(remaining_qty, resting_order->remaining_qty);
                    types::MatchId match_id = ++next_match_id_;
                    
                    // Deduct quantities
                    remaining_qty -= fill_qty;
                    resting_order->remaining_qty -= fill_qty;
                    level.total_qty -= fill_qty;

                    // Send OUCH Executed to Maker (Resting Firm)
                    network::outbound::OrderExecuted maker_exec;
                    maker_exec.order_id = resting_order->order_id;
                    maker_exec.match_id = match_id;
                    maker_exec.price = best_ask_price;
                    maker_exec.quantity = fill_qty;
                    maker_exec.liquidity_indicator = types::LiquidityInd::MAKER;
                    sendOuchMessage(maker_exec);

                    // Send OUCH Executed to Taker (Incoming Firm)
                    network::outbound::OrderExecuted taker_exec;
                    taker_exec.order_id = internal_order_id;
                    taker_exec.match_id = match_id;
                    taker_exec.price = best_ask_price;
                    taker_exec.quantity = fill_qty;
                    taker_exec.liquidity_indicator = types::LiquidityInd::TAKER;
                    sendOuchMessage(taker_exec);

                    // 3. Send ITCH Executed (Public Tape sees the resting order get hit)
                    network::itch::OrderExecutedMessage itch_exec;
                    itch_exec.order_reference_number = resting_order->order_id;
                    itch_exec.executed_shares = fill_qty;
                    itch_exec.match_id = match_id;
                    sendItchMessage(itch_exec);

                    if (resting_order->remaining_qty == 0) 
                    {
                        orderbook::Order* dead_order = resting_order;
                        resting_order = resting_order->next; 

                        // Remove from linked list in queue
                        if (dead_order->prev) dead_order->prev->next = dead_order->next;
                        else level.head = dead_order->next; // We were the head, note this will always be the case, but included just in case there are some edge cases

                        if (dead_order->next) dead_order->next->prev = dead_order->prev;
                        else level.tail = dead_order->prev; // We were the tail

                        level.order_count--;
                        
                        // Add back to stack
                        book->order_pool.release(dead_order);
                    }
                    else 
                    {
                        // If the resting order still has quantity, it means the incoming aggressive order hit 0. Break the inner loop.
                        break; 
                    }
                }

                // Update Book's Best Ask if the entire price level was wiped out
                if (level.head == nullptr) 
                {
                    // Basic O(N) Array Walk until we implement BitMap with __builtin_clzll
                    book->asks.best_idx++;
                    while (book->asks.best_idx < orderbook::max_price_level && 
                        book->asks.levels[book->asks.best_idx].head == nullptr) 
                    {
                        book->asks.best_idx++;
                    }
                }
            }
        }
        

        // Sell side matching
        else {

        }

        // Order is passive

        if (remaining_qty > 0) 
        {
            orderbook::Order* new_order = book->order_pool.alloc();
            if (UNLIKELY(new_order == nullptr)) {
                // Fatal memory exhaustion 
                return; 
            }

            new_order->order_id = internal_order_id;
            new_order->client_order_id = msg.client_order_id;
            new_order->firm_id = msg.firm_id;
            new_order->side = msg.side;
            new_order->price = msg.price;
            new_order->quantity = msg.quantity;
            new_order->remaining_qty = remaining_qty;
            
            // Find exact array index and link it
            orderbook::PriceLevelIndex& side_index = (msg.side == types::Side::BUY) ? book->bids : book->asks;
            uint32_t p_idx = side_index.priceToIndex(msg.price);
            orderbook::PriceLevel& level = side_index.levels[p_idx];

            // Insert into queue
            new_order->prev = level.tail;
            new_order->next = nullptr;
            if (level.tail != nullptr) {
                level.tail->next = new_order;
            } else {
                level.head = new_order; // First order at this price
            }
            level.tail = new_order;
            
            level.order_count++;
            level.total_qty += remaining_qty;

            // Update the Book's Best Price tracker
            if (msg.side == types::Side::BUY && (p_idx > side_index.best_idx || side_index.best_idx == std::numeric_limits<uint32_t>::max())) {
                side_index.best_idx = p_idx;
            } else if (msg.side == types::Side::SELL && p_idx < side_index.best_idx) {
                side_index.best_idx = p_idx;
            }

            // Add order to maps
            order_map_.emplace(internal_order_id, new_order);            
            client_order_map_.emplace(msg.client_order_id, internal_order_id);

            // Broadcast to the public
            network::itch::AddOrderMessage itch_add;
            itch_add.order_reference_number = internal_order_id;
            itch_add.buy_sell_indicator = msg.side;
            itch_add.shares = remaining_qty;
            itch_add.price = msg.price;
            sendItchMessage(itch_add);
        }   
    }

    void MatchingEngine::processCancelOrder(const network::inbound::CancelOrder& msg)
    {
    }

    void MatchingEngine::processEditOrder(const network::inbound::EditOrder& msg)
    {
    }


    // Publishing to network queues methods 

    void MatchingEngine::sendOuchMessage(const OuchMsg& msg) 
    {
        auto* slot = ouch_q_.getNextToWriteTo();
        
        if (LIKELY(slot != nullptr)) 
        {
            *slot = msg;  
            ouch_q_.updateWriteIndex();
        }
        else 
        {
            // queue full logic implement later
        }
    }

    void MatchingEngine::sendItchMessage(const ItchMsg& msg) 
    {
        auto* slot = itch_q_.getNextToWriteTo();
        
        if (LIKELY(slot != nullptr)) 
        {
            *slot = msg;
            itch_q_.updateWriteIndex();
        }
        else{
            // queue full logic implement later
        }
    }

} // namespace matching_engine