# ⚡ Async Logger — High-Performance Multi-Threaded Logger in C++17

A **high-performance, multi-threaded asynchronous file logger** built entirely from scratch in modern C++17 — no third-party libraries, no external dependencies.

The project is architected in three composable layers:

```
Layer 1 → Queue<T>          — Generic circular ring-buffer (single-threaded)
Layer 2 → BoundingQueue<T>  — Thread-safe bounded queue (mutex + condition variables)
Layer 3 → Logger            — Async file logger (producer-consumer pattern)
```

The benchmark produced and durably flushed **1,000,000 log messages** across **4 concurrent threads** into a real file (`benchmark_mt.log`), confirming correctness and performance under heavy contention. The log file and compiled binary are excluded from this repo via `.gitignore` — they are generated locally when you build and run the benchmark.

---

## 📁 Repository Structure

```
concurrency/
├── queue.cpp           # Layer 1: Generic circular ring-buffer
├── boundingQueue.cpp   # Layer 2: Thread-safe bounded queue
├── Logger.cpp          # Layer 3: Async file logger
├── benchmark.cpp       # Multi-threaded benchmark harness
├── .gitignore          # Excludes benchmark_mt.log and logger_app.exe
└── README.md
```

> **Not tracked by git:** `benchmark_mt.log` (output log) and `logger_app.exe` (compiled binary) are both listed in `.gitignore` and are generated locally when you build and run the benchmark.

---

## 🏗️ Architecture Deep Dive

### Full Data Flow

```
Thread 0 ──┐
Thread 1 ──┤──► logger.log(msg)   [non-blocking, returns instantly]
Thread 2 ──┤         │
Thread 3 ──┘         ▼
              ┌──────────────────────────────────┐
              │        BoundingQueue<string>      │
              │  ┌────────────────────────────┐  │
              │  │       Queue<string>         │  │
              │  │  circular ring-buffer       │  │
              │  │  capacity: 2^21 (2 097 152) │  │
              │  └────────────────────────────┘  │
              │  mutex + notFull_ + notEmpty_ CVs │
              └────────────────┬─────────────────┘
                               │  queue_.pop()   [blocking]
                               ▼
                    ┌─────────────────────┐
                    │  Consumer Thread    │  ← spawned inside Logger 
                    │  file_ << msg       │
                    │  file_.flush()      │  ← forced OS → disk on every write
                    └─────────────────────┘
                               │
                               ▼
                       benchmark_mt.log
```

---

## 📄 File-by-File Reference

---

### `queue.cpp` — Generic Circular Ring-Buffer

A templated, dynamically-resizing **circular buffer** (ring queue) — the raw, single-threaded foundation of the whole stack.

#### Key Implementation Details

| Feature | Detail |
|---|---|
| **Storage** | `std::unique_ptr<T[]>` heap array |
| **Capacity** | Always a power of 2 (starts at 8) |
| **Wraparound** | `(index + 1) & (capacity - 1)` — bitwise AND instead of expensive modulo |
| **Growth** | Doubles capacity when full; elements are linearly re-laid in the new buffer |
| **Rule of Five** | Copy constructor, move constructor, and unified copy-assignment via copy-and-swap idiom |
| **Error handling** | Throws `std::out_of_range` on `front()` / `pop()` when empty |

#### Public API

```cpp
Queue<int> q;              // default capacity: 8
Queue<int> q2(256);        // explicit starting capacity

q.push(42);                // copy push
q.push(std::move(val));    // move push (avoids copy for strings, etc.)

int& front = q.front();    // peek at front element
q.pop();                   // remove front element

bool empty = q.empty();    // O(1)
size_t n   = q.size();     // O(1)
```

#### Why power-of-2 capacity?

The hot path (`push` / `pop`) must update the front/back indices on every call.  
A naïve approach: `back_ = (back_ + 1) % capacity_` — integer division, slow.  
With power-of-2 capacity: `back_ = (back_ + 1) & (capacity_ - 1)` — single bitwise AND, essentially free.

---

### `boundingQueue.cpp` — Thread-Safe Bounded Queue

Wraps `Queue<T>` with a **mutex + two condition variables** to make it safe for any number of concurrent producers and consumers.

#### Key Implementation Details

| Feature | Detail |
|---|---|
| **Thread safety** | All operations protected by `std::mutex` |
| **Back-pressure** | `push()` blocks when size reaches `maxSize_` via `notFull_` condition variable |
| **Blocking pop** | `pop()` blocks until an item is available via `notEmpty_` condition variable |
| **Move support** | Separate `push(T&&)` overload to avoid unnecessary copies |

#### Public API

```cpp
BoundingQueue<std::string> bq(1024);  // max 1024 items in flight

// Producer side — blocks if queue is full (applies back-pressure)
bq.push("hello world");
bq.push(std::move(myString));

// Consumer side — blocks until an item is available
std::string item = bq.pop();

bq.empty();   // thread-safe size check
bq.size();    // thread-safe size query
```

#### Back-Pressure Explained

Without a bounded queue, a slow consumer (disk I/O) paired with fast producers (CPU-bound) would cause **unbounded memory growth** — the queue would absorb all messages until the process ran out of RAM.

`BoundingQueue` solves this: when the queue is full, `push()` blocks the calling producer thread on `notFull_.wait()`. This provides **automatic, zero-configuration back-pressure** — producers naturally slow down to match disk speed.

---

### `Logger.cpp` — Asynchronous File Logger

The `Logger` class ties everything together. It is the public-facing API that user code calls.

#### Key Implementation Details

| Feature | Detail |
|---|---|
| **Queue capacity** | Configurable (default 1024, benchmark uses 2,097,152) |
| **Consumer thread** | Single `std::thread` spawned in the constructor |
| **Shutdown** | **Poison pill** pattern — destructor pushes `""` as a sentinel |
| **I/O** | `std::ofstream` opened in `std::ios::app` (append mode) |
| **Flush** | `file_.flush()` called after every message — forces OS buffer → disk |
| **RAII** | File and thread lifetimes fully managed by the `Logger` object |

#### Public API

```cpp
// Construct — opens file, spawns background thread
Logger logger("app.log", 1048576);         // filename + queue capacity

// Log — non-blocking push to queue, returns immediately
logger.log("Order matched: BUY 100 AAPL @ 150.25");
logger.log(std::move(dynamicString));      // zero-copy move overload

// Destruct — pushes poison pill, joins consumer thread, closes file
// (happens automatically when logger goes out of scope)
```

#### Poison Pill Shutdown

The destructor does **not** set a `stop_flag` atomic and hope the consumer sees it. Instead it pushes an empty string `""` into the queue. The consumer will pop it in order — after processing all real messages — and exit cleanly. This guarantees:

1. **No messages are lost** — all messages pushed before destruction are flushed.
2. **No data races** — the sentinel travels through the same queue as the data.
3. **No busy-waiting** — the consumer thread blocks on the queue, not a flag.

---

### `benchmark.cpp` — Multi-Threaded Benchmark Harness

Stress-tests the logger under maximum concurrent load using a carefully designed measurement methodology.

#### Configuration

| Parameter | Value |
|---|---|
| Producer threads | 4 |
| Messages per thread | 250,000 |
| Total messages | **1,000,000** |
| Queue capacity | 2,097,152 (2^21) |
| Message content | `"[Producer N] Order matched: BUY 100 AAPL @ 150.25 | TS: 123456789"` |

#### Benchmark Methodology

**Problem:** If threads are launched sequentially with `emplace_back`, the first thread starts while the last thread hasn't been created yet — measurements include thread initialization time, not fair contention.

**Solution — Atomic Start Gun:**

```cpp
std::atomic<bool> start_gun{false};

// 1. Spawn all threads — they spin-wait on start_gun
for (int i = 0; i < NUM_THREADS; ++i) {
    producers.emplace_back([&]() {
        while (!start_gun.load(std::memory_order_acquire))
            std::this_thread::yield();          // spin until released
        // ... push 250,000 messages
    });
}

// 2. Give the OS 100ms to fully initialize all threads
std::this_thread::sleep_for(std::chrono::milliseconds(100));

// 3. Fire — all threads start competing simultaneously
start_push = high_resolution_clock::now();
start_gun.store(true, std::memory_order_release);
```

**Two separate time windows are measured:**

- **Enqueue Time** — from `start_gun = true` to all producer threads joined. Measures how fast producers can push messages into the queue.
- **Flush Time** — from all producers joined to `Logger` destructor returning. Measures how long the background consumer takes to drain the queue and flush to disk.

#### Sample Benchmark Output

```
Spawning 4 producer threads...
Firing starting gun...
All threads finished pushing. Waiting for background disk flush...

--- Multi-Threaded Benchmark Results ---
Total Logs Pushed:   1000000
Threads Competing:   4
Total Enqueue Time:  271 ms
Throughput:          3,690,040 messages/second
Avg latency per log: 0.271 microseconds
Flush Time:          4307 ms
```

> **Note:** Actual numbers vary by CPU, OS scheduler, and disk speed. `benchmark_mt.log` is **not included in this repo** (gitignored) — it is generated locally when you run the benchmark. The log file accumulates across runs because it is opened in append mode (`std::ios::app`). The numbers above were recorded on a Windows machine with GCC / MinGW.

---

## 🔑 Concurrency Concepts Demonstrated

| Concept | Where |
|---|---|
| **Circular ring-buffer** (power-of-2 optimisation) | `Queue<T>` |
| **Dynamic resizing** while preserving logical order | `Queue<T>::ensure_capacity()` |
| **Rule of Five / copy-and-swap idiom** | `Queue<T>` |
| **`std::mutex` + `std::condition_variable`** | `BoundingQueue<T>` |
| **Back-pressure** via blocking bounded queue | `BoundingQueue<T>` |
| **Producer-consumer pattern** | `Logger` + `BoundingQueue` |
| **RAII** resource management (file + thread) | `Logger` |
| **Poison pill** for clean thread shutdown | `Logger::~Logger()` |
| **`std::atomic<bool>` start gun** for synchronised thread launch | `benchmark.cpp` |
| **Separate enqueue vs. flush timing** | `benchmark.cpp` |
| **`std::memory_order_acquire` / `release`** for atomic synchronisation | `benchmark.cpp` |

---

## 🛠️ Building & Running

### Requirements

- **C++17** or later
- A standards-compliant compiler: GCC 7+, Clang 5+, or MSVC 2017+
- `std::thread` support (POSIX threads on Linux/macOS; built-in on MSVC)

---

### GCC / MinGW (Windows, Linux, macOS)

```bash
# Compile
g++ -std=c++17 -O2 -pthread benchmark.cpp -o logger_app

# Run
./logger_app
```

---

### MSVC (Visual Studio Developer Command Prompt)

```bash
# Compile
cl /std:c++17 /O2 /EHsc benchmark.cpp /Fe:logger_app.exe

# Run
logger_app.exe
```

---

### Clang

```bash
# Compile
clang++ -std=c++17 -O2 -pthread benchmark.cpp -o logger_app

# Run
./logger_app
```

> **Output:** Log messages are written to `benchmark_mt.log` in the working directory. The file is opened in **append mode**, so each run appends to it. Both `benchmark_mt.log` and the compiled binary are gitignored and will not be committed to the repository.

---

## 🧠 Design Decisions & Rationale

### Why a single consumer thread in `Logger`?

Multiple consumer threads would require locking around the `std::ofstream`, negating the benefit. A single dedicated I/O thread means the file handle is **never shared** — zero contention on the write side, and lines are written in a consistent order.

### Why `file_.flush()` after every write?

`std::ofstream` buffers writes in user-space. Without an explicit `flush()`, a crash or power outage could silently lose the last N messages still in the buffer. For a logger, **durability** is more important than maximum throughput.

### Why not `std::queue` from `<queue>`?

`std::queue` (backed by `std::deque`) uses fragmented heap allocations. The custom `Queue<T>` uses a **single contiguous array** — better cache locality on the hot `front()` / `push()` path, and completely avoids per-element heap allocation.

### Why copy-and-swap for `Queue::operator=`?

The copy-and-swap idiom gives correct self-assignment handling, strong exception safety, and code reuse — all via a single implementation. The temporary copy absorbs any exception before any mutation happens to `*this`.

---

## 📄 License

This project is open source and available under the [MIT License](LICENSE).
