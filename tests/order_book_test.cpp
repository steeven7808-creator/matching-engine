#include "order_book.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <vector>

using namespace me;

// ---------- empty book ----------

TEST(OrderBook, EmptyBookHasNoPrices) {
  OrderBook book;
  EXPECT_EQ(book.best_bid(), std::nullopt);
  EXPECT_EQ(book.best_ask(), std::nullopt);
  EXPECT_EQ(book.quantity_at(Side::Buy, 100), 0);
  EXPECT_FALSE(book.cancel(1));
}

TEST(OrderBook, OrderIntoEmptyBookRests) {
  OrderBook book;
  const AddResult result = book.add_limit(1, Side::Buy, 100, 5);
  EXPECT_EQ(result.status, AddStatus::Accepted);
  EXPECT_TRUE(result.trades.empty());
  EXPECT_EQ(book.best_bid(), 100);
  EXPECT_EQ(book.open_orders(), 1u);
}

// ---------- matching ----------

TEST(OrderBook, PricesThatDoNotCrossBothRest) {
  OrderBook book;
  book.add_limit(1, Side::Sell, 101, 5);
  EXPECT_TRUE(book.add_limit(2, Side::Buy, 100, 5).trades.empty());
  EXPECT_EQ(book.best_ask(), 101);
  EXPECT_EQ(book.best_bid(), 100);
}

TEST(OrderBook, FullFillEmptiesBothSides) {
  OrderBook book;
  book.add_limit(1, Side::Sell, 100, 5);
  const AddResult result = book.add_limit(2, Side::Buy, 100, 5);

  ASSERT_EQ(result.trades.size(), 1u);
  EXPECT_EQ(result.trades[0].maker_id, 1u);
  EXPECT_EQ(result.trades[0].taker_id, 2u);
  EXPECT_EQ(result.trades[0].quantity, 5);
  EXPECT_EQ(book.best_ask(), std::nullopt);
  EXPECT_EQ(book.best_bid(), std::nullopt);
  EXPECT_EQ(book.open_orders(), 0u);
}

TEST(OrderBook, PartialFillTradesAtMakerPriceAndRestsRemainder) {
  OrderBook book;
  book.add_limit(1, Side::Sell, 100, 5);
  const AddResult result = book.add_limit(2, Side::Buy, 102, 8);

  ASSERT_EQ(result.trades.size(), 1u);
  EXPECT_EQ(result.trades[0].price, 100);
  EXPECT_EQ(result.trades[0].quantity, 5);
  EXPECT_EQ(book.best_ask(), std::nullopt);
  EXPECT_EQ(book.best_bid(), 102);
  EXPECT_EQ(book.quantity_at(Side::Buy, 102), 3);
}

TEST(OrderBook, SellTakerMatchesHighestBidFirst) {
  OrderBook book;
  book.add_limit(1, Side::Buy, 99, 5);
  book.add_limit(2, Side::Buy, 101, 5);
  const AddResult result = book.add_limit(3, Side::Sell, 99, 7);

  ASSERT_EQ(result.trades.size(), 2u);
  EXPECT_EQ(result.trades[0].maker_id, 2u);
  EXPECT_EQ(result.trades[0].price, 101);
  EXPECT_EQ(result.trades[1].maker_id, 1u);
  EXPECT_EQ(result.trades[1].quantity, 2);
  EXPECT_EQ(book.quantity_at(Side::Buy, 99), 3);
}

TEST(OrderBook, TakerStopsAtItsLimitPrice) {
  OrderBook book;
  book.add_limit(1, Side::Sell, 100, 5);
  book.add_limit(2, Side::Sell, 101, 5);
  book.add_limit(3, Side::Sell, 102, 5);
  const AddResult result = book.add_limit(4, Side::Buy, 101, 20);

  EXPECT_EQ(result.trades.size(), 2u);
  EXPECT_EQ(book.best_ask(), 102);
  EXPECT_EQ(book.quantity_at(Side::Buy, 101), 10);
}

// ---------- time priority ----------

TEST(OrderBook, SamePriceTradesOldestFirst) {
  OrderBook book;
  book.add_limit(1, Side::Sell, 100, 5);
  book.add_limit(2, Side::Sell, 100, 5);
  const AddResult result = book.add_limit(3, Side::Buy, 100, 7);

  ASSERT_EQ(result.trades.size(), 2u);
  EXPECT_EQ(result.trades[0].maker_id, 1u);
  EXPECT_EQ(result.trades[0].quantity, 5);
  EXPECT_EQ(result.trades[1].maker_id, 2u);
  EXPECT_EQ(result.trades[1].quantity, 2);
}

TEST(OrderBook, PartiallyFilledMakerKeepsItsPlace) {
  OrderBook book;
  book.add_limit(1, Side::Sell, 100, 5);
  book.add_limit(2, Side::Sell, 100, 5);
  book.add_limit(3, Side::Buy, 100, 2);
  const AddResult result = book.add_limit(4, Side::Buy, 100, 3);

  ASSERT_EQ(result.trades.size(), 1u);
  EXPECT_EQ(result.trades[0].maker_id, 1u);
}

// ---------- cancel ----------

TEST(OrderBook, CancelRemovesOrderAndEmptyLevel) {
  OrderBook book;
  book.add_limit(1, Side::Buy, 100, 5);
  EXPECT_TRUE(book.cancel(1));
  EXPECT_EQ(book.best_bid(), std::nullopt);
  EXPECT_EQ(book.open_orders(), 0u);
  EXPECT_FALSE(book.cancel(1));
}

TEST(OrderBook, CancelFromMiddleKeepsQueueOrder) {
  OrderBook book;
  book.add_limit(1, Side::Sell, 100, 5);
  book.add_limit(2, Side::Sell, 100, 5);
  book.add_limit(3, Side::Sell, 100, 5);
  EXPECT_TRUE(book.cancel(2));
  const AddResult result = book.add_limit(4, Side::Buy, 100, 10);

  ASSERT_EQ(result.trades.size(), 2u);
  EXPECT_EQ(result.trades[0].maker_id, 1u);
  EXPECT_EQ(result.trades[1].maker_id, 3u);
}

TEST(OrderBook, CancelPartiallyFilledOrder) {
  OrderBook book;
  book.add_limit(1, Side::Sell, 100, 5);
  book.add_limit(2, Side::Buy, 100, 2);
  EXPECT_EQ(book.quantity_at(Side::Sell, 100), 3);
  EXPECT_TRUE(book.cancel(1));
  EXPECT_EQ(book.best_ask(), std::nullopt);
}

TEST(OrderBook, CancelFilledOrderFails) {
  OrderBook book;
  book.add_limit(1, Side::Sell, 100, 5);
  book.add_limit(2, Side::Buy, 100, 5);
  EXPECT_FALSE(book.cancel(1));
  EXPECT_FALSE(book.cancel(2));
}

// ---------- invalid input ----------

TEST(OrderBook, RejectsNonPositiveQuantity) {
  OrderBook book;
  EXPECT_EQ(book.add_limit(1, Side::Buy, 100, 0).status,
            AddStatus::InvalidQuantity);
  EXPECT_EQ(book.add_limit(1, Side::Buy, 100, -1).status,
            AddStatus::InvalidQuantity);
  EXPECT_EQ(book.open_orders(), 0u);
}

TEST(OrderBook, RejectsDuplicateIdWithoutChangingBook) {
  OrderBook book;
  book.add_limit(1, Side::Sell, 100, 5);
  const AddResult result = book.add_limit(1, Side::Buy, 100, 5);
  EXPECT_EQ(result.status, AddStatus::DuplicateId);
  EXPECT_TRUE(result.trades.empty());
  EXPECT_EQ(book.quantity_at(Side::Sell, 100), 5);
}

// ---------- randomized comparison with a slow, obvious model ----------

namespace {

// Keeps orders in arrival order and scans all of them for every match.
class NaiveBook {
 public:
  std::vector<Trade> add(Order taker) {
    std::vector<Trade> trades;
    while (taker.quantity > 0) {
      auto best = orders_.end();
      for (auto it = orders_.begin(); it != orders_.end(); ++it) {
        if (it->side == taker.side) continue;
        const bool crosses = taker.side == Side::Buy
                                 ? it->price <= taker.price
                                 : it->price >= taker.price;
        if (!crosses) continue;
        // Strict comparison: on equal prices the earlier order stays best.
        if (best == orders_.end() || (taker.side == Side::Buy
                                          ? it->price < best->price
                                          : it->price > best->price)) {
          best = it;
        }
      }
      if (best == orders_.end()) break;
      const Quantity traded = std::min(taker.quantity, best->quantity);
      trades.push_back({best->id, taker.id, best->price, traded});
      taker.quantity -= traded;
      best->quantity -= traded;
      if (best->quantity == 0) orders_.erase(best);
    }
    if (taker.quantity > 0) orders_.push_back(taker);
    return trades;
  }

  bool cancel(OrderId id) {
    const auto it = std::find_if(orders_.begin(), orders_.end(),
                                 [id](const Order& o) { return o.id == id; });
    if (it == orders_.end()) return false;
    orders_.erase(it);
    return true;
  }

  Quantity quantity_at(Side side, Price price) const {
    Quantity total = 0;
    for (const Order& o : orders_) {
      if (o.side == side && o.price == price) total += o.quantity;
    }
    return total;
  }

  std::size_t size() const { return orders_.size(); }

 private:
  std::vector<Order> orders_;
};

}  // namespace

TEST(OrderBook, RandomOperationsAgreeWithNaiveModel) {
  std::mt19937_64 rng(42);
  std::uniform_int_distribution<int> percent(0, 99);
  std::uniform_int_distribution<Price> price(95, 105);
  std::uniform_int_distribution<Quantity> quantity(1, 20);

  OrderBook book;
  NaiveBook model;
  OrderId next_id = 1;

  for (int step = 0; step < 20000; ++step) {
    SCOPED_TRACE(step);
    if (next_id > 1 && percent(rng) < 40) {
      const OrderId id =
          std::uniform_int_distribution<OrderId>(1, next_id - 1)(rng);
      ASSERT_EQ(book.cancel(id), model.cancel(id));
    } else {
      const Side side = percent(rng) < 50 ? Side::Buy : Side::Sell;
      const Order order{next_id++, side, price(rng), quantity(rng)};
      const std::vector<Trade> actual =
          book.add_limit(order.id, order.side, order.price, order.quantity)
              .trades;
      const std::vector<Trade> expected = model.add(order);
      ASSERT_EQ(actual.size(), expected.size());
      for (std::size_t i = 0; i < actual.size(); ++i) {
        ASSERT_EQ(actual[i].maker_id, expected[i].maker_id);
        ASSERT_EQ(actual[i].taker_id, expected[i].taker_id);
        ASSERT_EQ(actual[i].price, expected[i].price);
        ASSERT_EQ(actual[i].quantity, expected[i].quantity);
      }
    }
    ASSERT_EQ(book.open_orders(), model.size());
    for (Price p = 95; p <= 105; ++p) {
      ASSERT_EQ(book.quantity_at(Side::Buy, p), model.quantity_at(Side::Buy, p));
      ASSERT_EQ(book.quantity_at(Side::Sell, p),
                model.quantity_at(Side::Sell, p));
    }
    if (book.best_bid() && book.best_ask()) {
      ASSERT_LT(*book.best_bid(), *book.best_ask());  // never crossed
    }
  }
}
