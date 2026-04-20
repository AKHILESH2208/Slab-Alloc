#pragma once

#include <cstddef>
#include <new>

// Custom allocation functions
void* slab_alloc(std::size_t size, std::size_t alignment = alignof(std::max_align_t),
                 const char* file = __builtin_FILE(), int line = __builtin_LINE());

void slab_free(void* ptr, const char* file = __builtin_FILE(), int line = __builtin_LINE());

// Initialize thread-local mechanisms
void slab_allocator_init_thread();
void slab_allocator_cleanup_thread();

// Prints leak reports when memory is not freed
void slab_allocator_print_leaks();

// Helper macro to track allocations in C-style usage if needed
#define SLAB_ALLOC(size) slab_alloc((size), alignof(std::max_align_t), __FILE__, __LINE__)
#define SLAB_FREE(ptr) slab_free((ptr), __FILE__, __LINE__)

