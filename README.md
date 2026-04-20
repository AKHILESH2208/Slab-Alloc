# Slab-Alloc: High-Performance Thread-Safe Memory Allocator

[![Build Status](https://img.shields.io/badge/build-passing-brightgreen.svg)]()
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)]()
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)]()

**Slab-Alloc** is a custom, lock-free (fast-path), size-classed memory allocator built from scratch in C++20. Designed to bypass the global locking bottlenecks of standard `libc malloc()`, it is tailored for extreme low-latency environments—such as High-Frequency Trading (HFT), AAA Game Engines, and bare-metal GPU driver simulations.

## 🚀 Key Features

*   **Size-Classed Allocation**: Predictable, O(1) bucketing (16, 32, 64, ..., 4096 bytes) completely avoids external fragmentation.
*   **Lock-Free Thread-Local Cache (Fast Path)**: Each thread maintains its own private stash, enabling 99% of allocations/deallocations to occur with zero mutex contention or atomic operations. 
*   **Central Global Cache via OS `mmap`**: When local caches run dry, the allocator provisions a batch of 4KB+ chunks directly using OS-level `mmap` mapping, filling a concurrent global cache safe for multithreaded fallback.
*   **Robust Memory Safety**: 
    *   **Double-Free Detection**: Custom header metadata verifies chunk state boundaries using magic signatures (`0xDEADC0DE`, `0xDEADBEEF`) preventing double-free crashes or memory corruption cascades.
    *   **Buffer Overflow Protection**: Canary payload validation (`0x0BADF00D`) placed immediately after requested size ensures off-by-one errors are instantly fatally caught during deallocation.
*   **Built-in Leak Diagnostics**: Optionally tracks active allocations (via global lock or disabled via `-DSKIP_LEAK_TRACKER` for pure speed), reporting filename, line number, and bytes completely leaked on process exit.

## 💡 Industrial Use Cases

### 1. Game Engines & Simulation (e.g., Entity Component Systems)
Most game loops maintain a strict 16ms (60 FPS) budget. Creating and destroying thousands of bullets, particles, and enemies per frame using native `new`/`delete` causes catastrophic global thread locks and fragmentation. The Slab allocator resolves this by pre-fetching bulk memory pages and satisfying object constructions via lockless local pop/push stack mechanics. 

### 2. High-Frequency Trading (HFT)
Financial order books process millions of updates per second. Standard allocators fail determinism testing. Slab-Alloc is fully deterministic on the local fast path, providing consistent sub-microsecond `malloc/free` cycles, critical for hitting market trades.

### 3. GPU Driver & Embedded Design (Perfect for NVIDIA/AMD roles)
GPU "command buffers" require massive, high-throughput page mapping. Writing a scalable CPU-level allocator like this simulates the direct memory manipulation (address bounding, page pooling) required by low-level software engineers working on modern device drivers.

---

## 🛠️ Installation & Compilation

### Requirements
- C++20 Compatible Compiler (`clang++` or `g++`)
- UNIX/Linux/macOS (relies on `<sys/mman.h>`)

### Build Commands

The project ships with 3 pre-configured testing suites illustrating functionality:

1.  **Simulate Real-World Thread Engine (Demo Application)**
    Showcases thread-local caching, overloading class `new`/`delete`, and catching a contrived memory leak.
    ```bash
    clang++ -std=c++20 -Wall -Wextra -Iinclude src/slab_allocator.cpp src/main.cpp -o slab_alloc_demo
    ./slab_alloc_demo
    ```

2.  **Unit Tests (Sanity, Classes, Headers)**
    Verifies that basic memory, magic signatures, limits and large blocks behave as expected.
    ```bash
    clang++ -std=c++20 -Wall -Wextra -Iinclude src/slab_allocator.cpp tests/test_allocator.cpp -o slab_alloc_test
    ./slab_alloc_test
    ```

3.  **Maximum Performance Benchmarking**
    Pits `std::malloc` against Slab-Alloc doing multi-threaded burst allocations. Compile out the leak tracker diagnostic locks using `-DSKIP_LEAK_TRACKER` to demonstrate true lock-free scaling logic.
    ```bash
    clang++ -O3 -DSKIP_LEAK_TRACKER -std=c++20 -Iinclude src/slab_allocator.cpp bench/bench_allocator.cpp -o slab_alloc_bench
    ./slab_alloc_bench
    ```

---

## 📚 Instruction Manual & API Walkthrough

Including Slab-Alloc in your project is as simple as inserting `#include "slab_allocator.hpp"`.

### 1. Initialization (Crucial step!)
Because the lock-free design utilizes `thread_local` caching, **you must initialize the cache at the start of every newly spawned thread (or in `main()`)** before making requests.

```cpp
#include "slab_allocator.hpp"

void my_game_thread() {
    // 1. Init local cache
    slab_allocator_init_thread();

    // 2. Do work
}
```

### 2. Using C-Style Macro Allocations
If you require immediate generic allocations with full File/Line tracking metrics:
```cpp
// Request 32 bytes (aligns seamlessly internally)
void* buffer = SLAB_ALLOC(32);

// Must match with SLAB_FREE
SLAB_FREE(buffer);
```

### 3. Class-Level Operator Overloads (The Clean C++ Way)
You can directly override the `new` and `delete` heap operations on specific Objects so they route deterministically into the Slab Cache:
```cpp
#include "slab_allocator.hpp"

struct LowLatencyEntity {
    uint64_t id;
    float position[3];
    
    // Wire custom new
    void* operator new(size_t size) {
        return SLAB_ALLOC(size); 
    }
    
    // Wire custom delete
    void operator delete(void* ptr) {
        SLAB_FREE(ptr);
    }
};

// Usage transparent entirely to users:
LowLatencyEntity* entity = new LowLatencyEntity();
delete entity; // Instantly recycles to the local block cache!
```

### 4. Catching Memory Leaks
To dump any allocations that never reached a `SLAB_FREE` before program exit:
```cpp
int main() {
    slab_allocator_init_thread();

    void* leaked_buffer = SLAB_ALLOC(128); // Oops, forgot to free!

    slab_allocator_print_leaks();
    // Prints: "[Leak Report] 128 bytes leaked at src/game.cpp:15"
    return 0;
}
```
*(Remember: The leak tracker introduces a global lock during allocations. Compile with `-DSKIP_LEAK_TRACKER` for production builds to remove overhead!)*

---

### Internal Architecture

```mermaid
graph TD
    A[Thread 1] -->|Fast Path| B[(Thread Local Free Lists)]
    C[Thread 2] -->|Fast Path| D[(Thread Local Free Lists)]
    B -- Empty --> E[Global Mutex]
    D -- Empty --> E
    E --> F[Global Free List Array]
    F -- Empty (Refill) --> G[OS mmap 4KB Pages]
```

#### Final Note for Advanced Diagnostics:
If an invalid state is encountered (Overwriting the trailing buffer canary via out-of-bounds pointer arrays, or calling `free()` twice on the same pointer)—the allocator immediately routes output to `std::cerr` and invokes `std::abort()`. 

Happy Allocating!
