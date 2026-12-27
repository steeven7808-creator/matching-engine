#include "order_book.hpp"

#include <algorithm>
#include <iterator>

namespace me {

template <typename Levels, typename Crosses>
void OrderBook::match(Order& taker, Levels& opposite, Crosses crosses,
                      std::vector<Trade>& trades) {
  while (taker.quantity > 0 && !opposite.empty()) {
    const auto best = opposite.begin();
    if (!crosses(best->first)) break;

    Level& level = best->second;
    Order& maker = level.front();
    const Quantity traded = std::min(taker.quantity, maker.quantity);

    trades.push_back({maker.id, taker.id, maker.price, traded});
    taker.quantity -= traded;
    maker.quantity -= traded;

    if (maker.quantity == 0) {
      index_.erase(maker.id);  // before pop_front(): it destroys `maker`
      level.pop_front();
      if (level.empty()) opposite.erase(best);
    }
  }
}

template <typename Levels>
void OrderBook::rest(const Order& order, Levels& own_side) {
  Level& level = own_side[order.price];  // creates the level if missing
  level.push_back(order);
  index_[order.id] = std::prev(level.end());
}

template <typename Levels>
void OrderBook::remove(Level::iterator order, Levels& own_side) {
  const auto level = own_side.find(order->price);
  level->second.erase(order);
  if (level->second.empty()) own_side.erase(level);
}

AddResult OrderBook::add_limit(OrderId id, Side side, Price price,
                               Quantity quantity) {
  if (quantity <= 0) return {AddStatus::InvalidQuantity, {}};
  if (index_.count(id) != 0) return {AddStatus::DuplicateId, {}};

  AddResult result{AddStatus::Accepted, {}};
  Order taker{id, side, price, quantity};

  if (side == Side::Buy) {
    match(taker, asks_, [price](Price ask) { return ask <= price; },
          result.trades);
    if (taker.quantity > 0) rest(taker, bids_);
  } else {
    match(taker, bids_, [price](Price bid) { return bid >= price; },
          result.trades);
    if (taker.quantity > 0) rest(taker, asks_);
  }
  return result;
}

bool OrderBook::cancel(OrderId id) {
  const auto entry = index_.find(id);
  if (entry == index_.end()) return false;

  const Level::iterator order = entry->second;
  if (order->side == Side::Buy) {
    remove(order, bids_);
  } else {
    remove(order, asks_);
  }
  index_.erase(entry);
  return true;
}

std::optional<Price> OrderBook::best_bid() const {
  if (bids_.empty()) return std::nullopt;
  return bids_.begin()->first;
}

std::optional<Price> OrderBook::best_ask() const {
  if (asks_.empty()) return std::nullopt;
  return asks_.begin()->first;
}

Quantity OrderBook::quantity_at(Side side, Price price) const {
  // bids_ and asks_ have different types, so use a generic lambda.
  const auto sum = [price](const auto& levels) {
    Quantity total = 0;
    if (const auto it = levels.find(price); it != levels.end()) {
      for (const Order& order : it->second) total += order.quantity;
    }
    return total;
  };
  return side == Side::Buy ? sum(bids_) : sum(asks_);
}

std::size_t OrderBook::open_orders() const { return index_.size(); }

}  // namespace me
