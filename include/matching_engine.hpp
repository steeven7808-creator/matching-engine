#pragma once

#include <cstddef>
#include <functional>
#include <thread>
#include <variant>

#include "blocking_queue.hpp"
#include "order_book.hpp"

namespace me {

struct NewOrder {
  OrderId id;
  Side side;
  Price price;
  Quantity quantity;
};

struct CancelOrder {
  OrderId id;
};

using Command = std::variant<NewOrder, CancelOrder>;

// Any thread may submit(). One worker thread owns the book and applies the
// commands in queue order, so the matching code itself needs no locks.
class MatchingEngine {
 public:
  // Called on the worker thread. Must not throw or call stop().
  using TradeHandler = std::function<void(const Trade&)>;

  MatchingEngine(std::size_t queue_capacity, TradeHandler on_trade);
  ~MatchingEngine();

  MatchingEngine(const MatchingEngine&) = delete;
  MatchingEngine& operator=(const MatchingEngine&) = delete;

  // Blocks while the queue is full. Returns false after stop().
  bool submit(Command command);

  // Processes everything already queued, then joins the worker.
  // Call it from the owning thread only. Calling it twice is fine.
  void stop();

  // Only valid after stop(): join() makes the worker's writes visible here.
  const OrderBook& book() const { return book_; }

 private:
  void run();

  BlockingQueue<Command> queue_;
  OrderBook book_;
  TradeHandler on_trade_;
  std::thread worker_;  // last member: starts after everything it uses exists
};

}  // namespace me
