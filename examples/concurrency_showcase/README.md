# Concurrency Showcase (ThreadPool, Channel, Future, CancelToken)

A runnable example demonstrating **Kite C++20** concurrency primitives:

1. **ThreadPool + Async + Future + .then() + whenAll()** — executing asynchronous tasks on a thread pool, chaining non-blocking transformations, and awaiting heterogeneous futures together.
2. **Channel + ThreadGroup** — multi-threaded producer-consumer pipeline with bounded capacity (`capacity = 3`, automatic backpressure), range-based `for (auto item : channel)` iteration, and clean stream shutdown via `channel.close()`.
3. **Shared CancelToken** — a single cancellation token passed concurrently to `TcpSocket` and `Kite::Run(...)`, aborting blocking I/O operations immediately when `token.cancel()` is triggered by a watchdog thread.

## Build & Run

```bash
cmake -B build -DKITE_BUILD_EXAMPLES=ON
cmake --build build --target ConcurrencyShowcaseExample
./build/examples/concurrency_showcase/ConcurrencyShowcaseExample
```
