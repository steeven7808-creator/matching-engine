# Order Matching Engine

A small limit order book and matching engine for one instrument, written in C++17.
Orders enter through a thread-safe queue. One worker thread owns the book and
matches by price-time priority.

**Supported:** limit orders, cancels, partial fills, matching across several price levels.
**Out of scope:** networking, persistence, multiple instruments, GUI, market orders.

## Build and test

```bash
docker build -t me-dev .
docker run -it --rm -v "$PWD":/work me-dev

# inside the container
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug -j4
ctest --test-dir build/debug --output-on-failure
```

Sanitizers need separate build directories, because ASan and TSan cannot be combined:

```bash
cmake -S . -B build/asan -DCMAKE_BUILD_TYPE=Debug -DSANITIZE=address,undefined
cmake -S . -B build/tsan -DCMAKE_BUILD_TYPE=Debug -DSANITIZE=thread
```

Benchmark:

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release
cmake --build build/release -j4
./build/release/engine_bench
```

## Design

```
producer threads --> BlockingQueue --> worker thread --> OrderBook --> trade callback
```

| Decision | Reason | Cost |
|---|---|---|
| Prices are integer ticks | Exact comparison. Floating-point prices could split one price into two map keys | The caller must convert to ticks |
| `std::map` per side, bids sorted descending | `begin()` is always the best price, and levels stay sorted | Nodes are scattered in memory, so it is less cache-friendly than a flat array |
| `std::list` per price level | Oldest order first. Erasing one order leaves iterators to the others valid | One allocation per order |
| `unordered_map` from id to list iterator | Cancel finds the order without scanning the book | Must be kept in sync with the lists. The book is non-copyable, because a copy would hold iterators into the original |
| One thread owns the book | Matching needs no locks, and commands are applied in one clear order | Matching cannot use more than one core |
| Bounded queue with mutex and two condition variables | Simple to reason about. A full queue slows producers down instead of using unlimited memory | Lock and wake-up cost, see the benchmark |

### Rules

- A trade executes at the resting order's price.
- A partially filled resting order keeps its place in the queue.
- Quantity `<= 0` is rejected, and so is an id that is still in the book.
- Cancelling an unknown or filled order returns `false`.
- `stop()` processes everything already queued, then joins the worker.

### Complexity

P is the number of price levels on one side. Hash operations are average case.

| Operation | Cost |
|---|---|
| Best bid or ask | O(1) |
| Add an order that rests | O(log P) |
| Each fill | O(1) amortized |
| Cancel | O(log P): O(1) to find the order, O(log P) to find its level |

## Tests

23 GoogleTest cases cover empty book, full and partial fills, price and time priority,
cancels, invalid input, queue shutdown, and multiple producers and consumers.
One test runs 20,000 random operations and compares every step with a slow,
simple reference model.

All 23 pass with no reports under AddressSanitizer + UndefinedBehaviorSanitizer and
under ThreadSanitizer (GCC 13.3, ARM64 Linux). The random test can take several
minutes under ASan.

## Benchmark

Measured on 26 December 2026. Median of 5 runs.

| Throughput | Million commands/s | Min - max |
|---|---|---|
| Matching only, one thread | 16.02 | 16.00 - 16.26 |
| Through the mutex queue, one producer and one consumer | 3.82 | 3.48 - 4.22 |

| Latency | p50 | p99 |
|---|---|---|
| Matching only, per command | 83 ns | 167 ns |
| Queue + matching, orders arriving at 100,000/s | 8.0 µs | 17.8 µs |

**Environment:** Apple M3 Pro (11 cores, 18 GB), Ubuntu 24.04 ARM64 in Docker Desktop,
GCC 13.3.0, C++17, CMake Release (`-O3 -DNDEBUG`).

**Workload:** fixed random seed, 100,000 warm-up commands, then 1,000,000 measured
commands (200,000 per run for queue latency). About 50% are cancels, and 8,895 orders
rest in the book at the end.

**How to read the numbers**

- The clock moves in 41 ns steps, so 83 ns and 167 ns are about 2 and 4 steps. These
  latencies are coarse and include the cost of reading the clock. Throughput implies
  about 62 ns per command on average.
- Queue latency runs from the time an order was due to arrive, not from when it was
  pushed, so delays in the producer are counted too.
- At 100,000 orders/s the consumer is usually idle between orders. The microsecond
  latency is probably dominated by waking its thread, but this was not measured separately.

## Known limitations

- The benchmark ran in a virtual machine without CPU pinning, on synthetic orders.
  It does not represent production trading latency.
- `MatchingEngine` reports trades only. A producer is not told that an order was
  rejected or that a cancel failed.
- An id can be reused after its order is filled or cancelled.
- Every resting order allocates memory. A pool allocator or flat price array would
  probably be faster.
- If memory runs out while an order is being added, the book may be left inconsistent.
- There is no lock-free queue yet, so there is nothing to compare the mutex queue with.
