#include "matching_engine.hpp"

#include <utility>

namespace me {

MatchingEngine::MatchingEngine(std::size_t queue_capacity,
                               TradeHandler on_trade)
    : queue_(queue_capacity),
      on_trade_(std::move(on_trade)),
      worker_([this] { run(); }) {}

MatchingEngine::~MatchingEngine() { stop(); }

bool MatchingEngine::submit(Command command) {
  return queue_.push(std::move(command));
}

void MatchingEngine::stop() {
  queue_.close();
  if (worker_.joinable()) worker_.join();
}

void MatchingEngine::run() {
  while (const std::optional<Command> command = queue_.pop()) {
    if (const auto* order = std::get_if<NewOrder>(&*command)) {
      const AddResult result = book_.add_limit(order->id, order->side,
                                               order->price, order->quantity);
      if (on_trade_) {
        for (const Trade& trade : result.trades) on_trade_(trade);
      }
    } else {
      book_.cancel(std::get<CancelOrder>(*command).id);
    }
  }
}

}  // namespace me
