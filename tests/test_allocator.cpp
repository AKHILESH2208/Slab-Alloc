#include "slab_allocator.hpp"
#include <iostream>
#include <vector>

void test_basic_allocation() {
    int* ptr = static_cast<int*>(SLAB_ALLOC(sizeof(int)));
    *ptr = 42;
    if (*ptr != 42) {
        std::cerr << "TEST FAILED: Data corruption on fresh alloc\n";
        exit(1);
    }
    SLAB_FREE(ptr);
    std::cout << "test_basic_allocation passed.\n";
}

void test_size_classes() {
    for (int size = 10; size <= 4000; size *= 2) {
        void* mem = SLAB_ALLOC(size);
        if (!mem) exit(1);
        SLAB_FREE(mem);
    }
    std::cout << "test_size_classes passed.\n";
}

int main() {
    slab_allocator_init_thread();
    
    std::cout << "--- RUNNING TESTS ---\n";
    test_basic_allocation();
    test_size_classes();
    
    std::cout << "ALL TESTS PASSED.\n";
    return 0;
}
