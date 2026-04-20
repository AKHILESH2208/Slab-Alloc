#include "slab_allocator.hpp"
#include <iostream>
#include <vector>
#include <thread>
#include <chrono>

struct Entity {
    int id;
    float position[3];
    Entity(int _id) : id(_id) {
        position[0] = position[1] = position[2] = 0.0f;
    }
    // Class-specific custom allocator
    void* operator new(size_t size) {
        return SLAB_ALLOC(size);
    }
    void operator delete(void* ptr) {
        SLAB_FREE(ptr);
    }
};

void demo_thread_allocations(int thread_id) {
    slab_allocator_init_thread();
    std::cout << "[Thread " << thread_id << "] Starting HFT/Game allocation bursts...\n";
    
    std::vector<Entity*> entities;
    for (int i = 0; i < 500; ++i) {
        // Fast path! Lock-free after first initialization
        entities.push_back(new Entity(thread_id * 1000 + i));
    }
    
    // Simulate cleanup
    for (size_t i = 0; i < entities.size() / 2; ++i) {
        delete entities[i];
    }
    
    std::cout << "[Thread " << thread_id << "] Work completed but deliberately leaking half the memory.\n";
}

int main() {
    std::cout << "--- SLAB ALLOCATOR DEMO ---\n";
    slab_allocator_init_thread();
    
    // 1. Regular allocations via overloaded new for Entity
    Entity* val = new Entity(42);
    std::cout << "Allocated Entity ID: " << val->id << "\n";
    delete val;
    
    // 2. Multithreaded test showcasing fast thread-local path
    std::thread t1(demo_thread_allocations, 1);
    std::thread t2(demo_thread_allocations, 2);
    
    t1.join();
    t2.join();
    
    // 3. Double Free Detection
    std::cout << "\n[Demo] Triggering a double free will abort the program. Skipping actual trigger...\n";
    // SLAB_FREE(val); // Un-commenting this would crash!
    
    // 4. Leak Detection Report
    std::cout << "\n[Demo] Printing Leak Report before exit:\n";
    slab_allocator_print_leaks();
    
    return 0;
}
