#include <gtest/gtest.h>

#include <thread>
#include <vector>

#include "blocking_queue.hpp"
#include "matching_engine.hpp"

using namespace me;

TEST(BlockingQueue, IsFifo) {
  BlockingQueue<int> queue(3);
  queue.push(1);
  queue.push(2);
  queue.push(3);
  EXPECT_EQ(queue.pop(), 1);
  EXPECT_EQ(queue.pop(), 2);
  EXPECT_EQ(queue.pop(), 3);
}

TEST(BlockingQueue, CloseRejectsPushButDrainsItems) {
  BlockingQueue<int> queue(2);
  queue.push(1);
  queue.close();
  EXPECT_FALSE(queue.push(2));
  EXPECT_EQ(queue.pop(), 1);
  EXPECT_EQ(queue.pop(), std::nullopt);
}

TEST(BlockingQueue, CloseWakesWaitingConsumer) {
  BlockingQueue<int> queue(1);
  std::thread consumer([&] { EXPECT_EQ(queue.pop(), std::nullopt); });
  queue.close();
  consumer.join();
}

TEST(BlockingQueue, CloseWakesWaitingProducer) {
  BlockingQueue<int> queue(1);
  queue.push(1);
  std::thread producer([&] { EXPECT_FALSE(queue.push(2)); });
  queue.close();
  producer.join();
}

TEST(BlockingQueue, ManyProducersAndConsumersLoseAndDuplicateNothing) {
  constexpr int kProducers = 4;
  constexpr int kConsumers = 3;
  constexpr int kPerProducer = 5000;
  BlockingQueue<int> queue(16);  // small, so producers really block

  std::vector<std::vector<int>> received(kConsumers);
  std::vector<std::thread> consumers;
  for (int c = 0; c < kConsumers; ++c) {
    consumers.emplace_back([&queue, &mine = received[c]] {
      while (const auto value = queue.pop()) mine.push_back(*value);
    });
  }
  std::vector<std::thread> producers;
  for (int p = 0; p < kProducers; ++p) {
    producers.emplace_back([&queue, p] {
      for (int i = 0; i < kPerProducer; ++i) queue.push(p * kPerProducer + i);
    });
  }
  for (auto& t : producers) t.join();
  queue.close();
  for (auto& t : consumers) t.join();

  std::vector<int> seen(kProducers * kPerProducer, 0);
  for (const auto& values : received) {
    for (const int v : values) ++seen[v];
  }
  for (const int count : seen) ASSERT_EQ(count, 1);
}

TEST(MatchingEngine, StopProcessesQueuedCommandsThenRejects) {
  std::vector<Trade> trades;
  MatchingEngine engine(8, [&](const Trade& t) { trades.push_back(t); });
  EXPECT_TRUE(engine.submit(NewOrder{1, Side::Sell, 100, 5}));
  EXPECT_TRUE(engine.submit(NewOrder{2, Side::Sell, 101, 5}));
  EXPECT_TRUE(engine.submit(CancelOrder{2}));
  EXPECT_TRUE(engine.submit(NewOrder{3, Side::Buy, 101, 8}));
  engine.stop();

  ASSERT_EQ(trades.size(), 1u);
  EXPECT_EQ(trades[0].maker_id, 1u);
  EXPECT_EQ(engine.book().quantity_at(Side::Buy, 101), 3);
  EXPECT_EQ(engine.book().open_orders(), 1u);
  EXPECT_FALSE(engine.submit(CancelOrder{3}));
  engine.stop();  // second call is harmless
}

TEST(MatchingEngine, ConcurrentProducersConserveQuantity) {
  constexpr int kPerThread = 5000;
  Quantity traded = 0;  // written by the worker, read after stop()
  MatchingEngine engine(64, [&](const Trade& t) { traded += t.quantity; });

  // Two buyers and two sellers, all at one price: everything must trade.
  std::vector<std::thread> producers;
  for (int p = 0; p < 4; ++p) {
    producers.emplace_back([&engine, p] {
      const Side side = p % 2 == 0 ? Side::Buy : Side::Sell;
      for (int i = 0; i < kPerThread; ++i) {
        const auto id = static_cast<OrderId>(p * kPerThread + i);
        engine.submit(NewOrder{id, side, 100, 1});
      }
    });
  }
  for (auto& t : producers) t.join();
  engine.stop();

  EXPECT_EQ(traded, 2 * kPerThread);
  EXPECT_EQ(engine.book().open_orders(), 0u);
}
