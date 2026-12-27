#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

namespace me {

using OrderId = std::uint64_t;
using Price = std::int64_t;     // integer ticks, never floating point
using Quantity = std::int64_t;  // signed, so a bad subtraction shows up as < 0

enum class Side { Buy, Sell };

struct Order {
  OrderId id;
  Side side;
  Price price;
  Quantity quantity;  // remaining, not original
};

struct Trade {
  OrderId maker_id;  // was resting in the book
  OrderId taker_id;  // just arrived
  Price price;       // always the maker's price
  Quantity quantity;
};

enum class AddStatus { Accepted, InvalidQuantity, DuplicateId };

struct AddResult {
  AddStatus status;
  std::vector<Trade> trades;  // in execution order
};

// Limit order book for one instrument. Not thread-safe: one thread owns it.
//
// Rules:
//  - quantity <= 0 is rejected and the book is unchanged
//  - an id that is still resting in the book is rejected as a duplicate
//  - cancelling an unknown (or already filled) id returns false
class OrderBook {
 public:
  OrderBook() = default;

  // index_ holds iterators into this object's own lists. A copy would hold
  // iterators into the original, so copying is disabled.
  OrderBook(const OrderBook&) = delete;
  OrderBook& operator=(const OrderBook&) = delete;

  AddResult add_limit(OrderId id, Side side, Price price, Quantity quantity);
  bool cancel(OrderId id);

  std::optional<Price> best_bid() const;
  std::optional<Price> best_ask() const;
  Quantity quantity_at(Side side, Price price) const;  // 0 if no such level
  std::size_t open_orders() const;

 private:
  using Level = std::list<Order>;  // front = oldest = first to trade

  // Trades `taker` against the opposite side until it is filled or prices no
  // longer cross. Reduces taker.quantity to whatever is left over.
  template <typename Levels, typename Crosses>
  void match(Order& taker, Levels& opposite, Crosses crosses,
             std::vector<Trade>& trades);

  template <typename Levels>
  void rest(const Order& order, Levels& own_side);

  template <typename Levels>
  void remove(Level::iterator order, Levels& own_side);

  std::map<Price, Level, std::greater<Price>> bids_;  // begin() = highest
  std::map<Price, Level> asks_;                       // begin() = lowest
  std::unordered_map<OrderId, Level::iterator> index_;
};

}  // namespace me
