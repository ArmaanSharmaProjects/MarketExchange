#pragma once
#include <unordered_map>
#include <types/messages.h>
#include <orderbook/orderbook.h>
#include <types/spsc_queue.h>
#include <variant>
#include <types/itch.h>

namespace matching_engine {

    // Wrap all possible messages into single variant types
    using InboundMsg = std::variant<network::inbound::NewOrder, 
                                    network::inbound::CancelOrder, 
                                    network::inbound::EditOrder>;

    using OuchMsg    = std::variant<network::outbound::OrderAccepted, 
                                    network::outbound::OrderExecuted, 
                                    network::outbound::OrderCancelled, 
                                    network::outbound::OrderReplaced, 
                                    network::outbound::OrderRejected>;

    using ItchMsg    = std::variant<network::itch::AddOrderMessage, 
                                    network::itch::OrderExecutedMessage, 
                                    network::itch::OrderCancelMessage, 
                                    network::itch::OrderDeleteMessage, 
                                    network::itch::OrderReplaceMessage>;

    // Defining queues
    static constexpr std::size_t QUEUE_CAPACITY = 4096;
    using InboundQueue = utils::SPSCQueue<InboundMsg, QUEUE_CAPACITY>;
    using OuchQueue    = utils::SPSCQueue<OuchMsg, QUEUE_CAPACITY>;
    using ItchQueue    = utils::SPSCQueue<ItchMsg, QUEUE_CAPACITY>;

class MatchingEngine {
public:
    // updated to take input of queues
    explicit MatchingEngine(orderbook::MarketExchange& exchange, InboundQueue& inbound_q, OuchQueue& ouch_q, ItchQueue&itch_q);

    void processNewOrder   (const network::inbound::NewOrder&    msg);
    void processCancelOrder(const network::inbound::CancelOrder& msg);
    void processEditOrder  (const network::inbound::EditOrder&   msg);

private:
    void tryMatch      (orderbook::OrderBook& book, orderbook::Order* incoming);
    void addToBook     (orderbook::OrderBook& book, orderbook::Order* order);
    void removeFromBook(orderbook::OrderBook& book, orderbook::Order* order);
    void removeFromSide(orderbook::PriceLevelIndex& side, orderbook::Order* order);

    // orderbook::Order* allocOrder();
    // void              freeOrder(orderbook::Order* order);

    orderbook::MarketExchange& exchange_;

    // Added queue types and methods to send data
    InboundQueue& inbound_q_;
    OuchQueue&    ouch_q_;
    ItchQueue&    itch_q_;
    void sendOuchMessage(const OuchMsg& msg);
    void sendItchMessage(const ItchMsg& msg);

    types::OrderId next_order_id_{ 0 };
    types::MatchId next_match_id_{ 0 };

    using OrderEntry = std::pair<orderbook::Order*, orderbook::OrderBook*>;
    std::unordered_map<types::OrderId, OrderEntry> order_map_;
    std::unordered_map<types::ClientOrderId, OrderEntry>       client_order_map_;

    // orderbook::Order* free_list_{ nullptr };

};

} 
