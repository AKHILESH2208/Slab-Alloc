#include "slab_allocator.hpp"
#include <iostream>
#include <chrono>
#include <vector>
#include <thread>
#include <cstdlib>

const int ITERATIONS = 1000000;
const int NUM_THREADS = 4;

void bench_malloc() {
    for (int i = 0; i < ITERATIONS; ++i) {
        void* ptr = std::malloc(32);
        std::free(ptr);
    }
}

void bench_slab() {
    slab_allocator_init_thread();
    for (int i = 0; i < ITERATIONS; ++i) {
        void* ptr = SLAB_ALLOC(32);
        SLAB_FREE(ptr);
    }
}

int main() {
    std::cout << "--- BENCHMARK START ---\n";
    
    // Malloc
    auto t1 = std::chrono::high_resolution_clock::now();
    std::vector<std::thread> thread_pool;
    for (int i = 0; i < NUM_THREADS; ++i) thread_pool.emplace_back(bench_malloc);
    for (auto& t : thread_pool) t.join();
    auto t2 = std::chrono::high_resolution_clock::now();
    
    auto ms_malloc = std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count();
    std::cout << "std::malloc multi-thread took: " << ms_malloc << " ms\n";
    
    thread_pool.clear();
    
    // Slab
    t1 = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < NUM_THREADS; ++i) thread_pool.emplace_back(bench_slab);
    for (auto& t : thread_pool) t.join();
    t2 = std::chrono::high_resolution_clock::now();
    
    auto ms_slab = std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count();
    std::cout << "Slab allocator lock-free fast-path took: " << ms_slab << " ms\n";
    
    return 0;
}
