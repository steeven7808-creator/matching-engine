// Latency and throughput benchmark. Build with -DCMAKE_BUILD_TYPE=Release.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <random>
#include <thread>
#include <variant>
#include <vector>

#include "blocking_queue.hpp"
#include "matching_engine.hpp"
#include "order_book.hpp"

using namespace me;
using Clock = std::chrono::steady_clock;

namespace {

constexpr std::size_t kWarmup = 100'000;  // fills the book, never measured
constexpr std::size_t kMeasured = 1'000'000;
constexpr std::size_t kPool = 10'000;  // ids kept as candidates for cancelling
constexpr std::size_t kQueueCapacity = 1024;
constexpr int kRuns = 5;
constexpr std::int64_t kPacedRate = 100'000;  // orders per second

// Keeps results observable so the compiler cannot drop the work.
std::uint64_t g_sink = 0;

std::int64_t ns_between(Clock::time_point a, Clock::time_point b) {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(b - a).count();
}

// Fixed seed, so every run sees the same orders. Once the pool is full about
// half the commands are cancels, which keeps the book size roughly stable.
std::vector<Command> make_commands(std::size_t count) {
  std::mt19937_64 rng(12345);
  std::uniform_int_distribution<int> coin(0, 1);
  std::uniform_int_distribution<Price> bid(9'950, 10'005);
  std::uniform_int_distribution<Price> ask(9'995, 10'050);
  std::uniform_int_distribution<Quantity> quantity(1, 100);

  std::vector<Command> commands;
  commands.reserve(count);
  std::vector<OrderId> pool;
  OrderId next_id = 1;
  while (commands.size() < count) {
    if (pool.size() >= kPool && coin(rng) == 0) {
      const std::size_t i =
          std::uniform_int_distribution<std::size_t>(0, pool.size() - 1)(rng);
      commands.push_back(CancelOrder{pool[i]});
      pool[i] = pool.back();
      pool.pop_back();
    } else {
      const bool buy = coin(rng) == 0;
      commands.push_back(NewOrder{next_id, buy ? Side::Buy : Side::Sell,
                                  buy ? bid(rng) : ask(rng), quantity(rng)});
      pool.push_back(next_id++);
    }
  }
  return commands;
}

void apply(OrderBook& book, const Command& command) {
  if (const auto* o = std::get_if<NewOrder>(&command)) {
    g_sink += book.add_limit(o->id, o->side, o->price, o->quantity)
                  .trades.size();
  } else {
    g_sink += book.cancel(std::get<CancelOrder>(command).id) ? 1 : 0;
  }
}

struct Percentiles {
  std::int64_t p50, p99;
};

Percentiles percentiles(std::vector<std::int64_t> samples) {
  std::sort(samples.begin(), samples.end());
  return {samples[samples.size() / 2], samples[samples.size() * 99 / 100]};
}

template <typename T>
T median(std::vector<T> values) {
  std::sort(values.begin(), values.end());
  return values[values.size() / 2];
}

// Smallest non-zero step the clock can show.
std::int64_t clock_step_ns() {
  std::int64_t step = 1'000'000;
  for (int i = 0; i < 100'000; ++i) {
    const auto a = Clock::now();
    auto b = Clock::now();
    while (b == a) b = Clock::now();
    step = std::min(step, ns_between(a, b));
  }
  return step;
}

// Matching only, one thread, no queue. The clock is read twice in total.
double core_throughput(const std::vector<Command>& commands) {
  OrderBook book;
  for (std::size_t i = 0; i < kWarmup; ++i) apply(book, commands[i]);
  const auto start = Clock::now();
  for (std::size_t i = kWarmup; i < commands.size(); ++i) {
    apply(book, commands[i]);
  }
  return kMeasured * 1e9 / static_cast<double>(ns_between(start, Clock::now()));
}

// Same work, timed per command. Includes the cost of reading the clock.
Percentiles core_latency(const std::vector<Command>& commands) {
  OrderBook book;
  for (std::size_t i = 0; i < kWarmup; ++i) apply(book, commands[i]);
  std::vector<std::int64_t> samples;
  samples.reserve(kMeasured);
  for (std::size_t i = kWarmup; i < commands.size(); ++i) {
    const auto start = Clock::now();
    apply(book, commands[i]);
    samples.push_back(ns_between(start, Clock::now()));
  }
  return percentiles(std::move(samples));
}

// One producer pushing as fast as it can, one consumer matching.
double queue_throughput(const std::vector<Command>& commands) {
  BlockingQueue<Command> queue(kQueueCapacity);
  OrderBook book;
  for (std::size_t i = 0; i < kWarmup; ++i) apply(book, commands[i]);

  const auto start = Clock::now();
  std::thread consumer([&] {
    while (const auto command = queue.pop()) apply(book, *command);
  });
  for (std::size_t i = kWarmup; i < commands.size(); ++i) {
    queue.push(commands[i]);
  }
  queue.close();
  consumer.join();
  return kMeasured * 1e9 / static_cast<double>(ns_between(start, Clock::now()));
}

struct Timed {
  Command command;
  Clock::time_point due;
};

// Orders arrive at a fixed rate. Latency runs from when an order was *due* to
// when matching finished, so a stalled producer cannot hide queueing delay
// (the "coordinated omission" mistake).
Percentiles paced_latency(const std::vector<Command>& commands) {
  constexpr std::size_t kSamples = 200'000;
  BlockingQueue<Timed> queue(kQueueCapacity);
  OrderBook book;
  for (std::size_t i = 0; i < kWarmup; ++i) apply(book, commands[i]);

  std::vector<std::int64_t> samples;
  samples.reserve(kSamples);
  std::thread consumer([&] {
    while (const auto item = queue.pop()) {
      apply(book, item->command);
      samples.push_back(ns_between(item->due, Clock::now()));
    }
  });
  const auto gap = std::chrono::nanoseconds(1'000'000'000 / kPacedRate);
  auto due = Clock::now();
  for (std::size_t i = 0; i < kSamples; ++i) {
    due += gap;
    while (Clock::now() < due) {
    }  // spin: sleeping is far too coarse for a 10 us gap
    queue.push(Timed{commands[kWarmup + i], due});
  }
  queue.close();
  consumer.join();
  return percentiles(std::move(samples));
}

template <typename Benchmark>
void report_throughput(const char* name, Benchmark run) {
  std::vector<double> results;
  for (int i = 0; i < kRuns; ++i) results.push_back(run());
  const auto [low, high] = std::minmax_element(results.begin(), results.end());
  std::printf("| %-34s | %6.2f | %6.2f - %6.2f |\n", name,
              median(results) / 1e6, *low / 1e6, *high / 1e6);
}

template <typename Benchmark>
void report_latency(const char* name, Benchmark run) {
  std::vector<std::int64_t> p50, p99;
  for (int i = 0; i < kRuns; ++i) {
    const Percentiles p = run();
    p50.push_back(p.p50);
    p99.push_back(p.p99);
  }
  std::printf("| %-34s | %8lld | %8lld |\n", name,
              static_cast<long long>(median(p50)),
              static_cast<long long>(median(p99)));
}

}  // namespace

int main() {
#ifndef NDEBUG
  std::printf("WARNING: not a Release build, do not quote these numbers\n\n");
#endif
  const auto commands = make_commands(kWarmup + kMeasured);

  OrderBook book;
  std::size_t cancels = 0;
  for (const Command& c : commands) {
    cancels += std::holds_alternative<CancelOrder>(c) ? 1 : 0;
    apply(book, c);
  }

#if defined(__aarch64__)
  const char* arch = "aarch64";
#elif defined(__x86_64__)
  const char* arch = "x86_64";
#else
  const char* arch = "unknown";
#endif
  std::printf("compiler: %s, %s, %u hardware threads\n", __VERSION__, arch,
              std::thread::hardware_concurrency());
  std::printf("clock step: %lld ns\n",
              static_cast<long long>(clock_step_ns()));
  std::printf("workload: %zu commands (%zu warm-up), %.0f%% cancels, "
              "%zu orders resting at the end\n",
              commands.size(), kWarmup, 100.0 * cancels / commands.size(),
              book.open_orders());
  std::printf("median of %d runs\n\n", kRuns);

  std::printf("| Throughput (million commands/s)    | median | min - max       |\n");
  std::printf("|---|---|---|\n");
  report_throughput("matching only", [&] { return core_throughput(commands); });
  report_throughput("through mutex queue",
                    [&] { return queue_throughput(commands); });

  std::printf("\n| Latency (ns)                       | p50      | p99      |\n");
  std::printf("|---|---|---|\n");
  report_latency("matching only", [&] { return core_latency(commands); });
  report_latency("queue + matching, 100k orders/s",
                 [&] { return paced_latency(commands); });

  std::printf("\n(checksum %llu)\n", static_cast<unsigned long long>(g_sink));
}
