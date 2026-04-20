#include "slab_allocator.hpp"
#include <iostream>
#include <mutex>
#include <atomic>
#include <thread>
#include <vector>
#include <sys/mman.h>
#include <cstdlib>
#include <cstring>
#include <cstdint>

static constexpr uint32_t MAGIC_ALLOCATED = 0xDEADC0DE;
static constexpr uint32_t MAGIC_FREED     = 0xDEADBEEF;
static constexpr uint32_t CANARY_VAL      = 0x0BADF00D;
static constexpr size_t PAGE_SIZE         = 4096;
static constexpr int NUM_CLASSES          = 9;

static const size_t SIZE_CLASSES[NUM_CLASSES] = {
    16, 32, 64, 128, 256, 512, 1024, 2048, 4096
};

static inline int get_class_index(size_t size) {
    for (int i = 0; i < NUM_CLASSES; ++i) {
        if (size <= SIZE_CLASSES[i]) return i;
    }
    return -1;
}

struct alignas(16) BlockHeader {
    uint32_t magic;
    uint32_t size;
    int class_idx;
    bool is_free;
    const char* file;
    int line;
    BlockHeader* next_free;
    
    void* get_user_ptr() { return this + 1; }
    
    uint32_t* get_canary_ptr() {
        return reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(this + 1) + size);
    }
};

static constexpr size_t HEADER_SIZE = sizeof(BlockHeader);
static constexpr size_t CANARY_SIZE = sizeof(uint32_t);

static std::mutex g_global_cache_mutex;
static BlockHeader* g_global_free_lists[NUM_CLASSES] = {nullptr};
static std::atomic<size_t> g_total_allocated{0};

static std::mutex g_active_blocks_mutex;
static std::vector<BlockHeader*> g_active_blocks;

struct ThreadCache {
    BlockHeader* free_lists[NUM_CLASSES];
    ThreadCache() {
        std::memset(free_lists, 0, sizeof(free_lists));
    }
};
static thread_local ThreadCache* t_cache = nullptr;

static void* os_allocate_chunk(size_t chunk_size) {
    void* ptr = mmap(nullptr, chunk_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (ptr == MAP_FAILED) {
        std::cerr << "mmap failed for size: " << chunk_size << "\n";
        std::abort();
    }
    return ptr;
}

static void refill_global_cache(int class_idx) {
    size_t alloc_size = SIZE_CLASSES[class_idx];
    size_t total_block_size = HEADER_SIZE + alloc_size + CANARY_SIZE;
    total_block_size = (total_block_size + 15) & ~15; 
    
    size_t fetch_bytes = PAGE_SIZE * 4; 
    int blocks_to_create = fetch_bytes / total_block_size;
    if (blocks_to_create < 1) blocks_to_create = 1;
    
    char* raw_mem = static_cast<char*>(os_allocate_chunk(blocks_to_create * total_block_size));
    
    for (int i = 0; i < blocks_to_create; ++i) {
        BlockHeader* header = reinterpret_cast<BlockHeader*>(raw_mem + (i * total_block_size));
        header->magic = MAGIC_FREED;
        header->size = alloc_size;
        header->class_idx = class_idx;
        header->is_free = true;
        header->file = nullptr;
        header->line = 0;
        
        header->next_free = g_global_free_lists[class_idx];
        g_global_free_lists[class_idx] = header;
    }
}

void slab_allocator_init_thread() {
    if (!t_cache) {
        void* raw = std::malloc(sizeof(ThreadCache));
        t_cache = new (raw) ThreadCache();
    }
}

void* slab_alloc(std::size_t size, [[maybe_unused]] std::size_t alignment, const char* file, int line) {
    if (!t_cache) slab_allocator_init_thread();int class_idx = get_class_index(size);
    if (class_idx == -1) {
        size_t alloc_size = size;
        size_t total_size = HEADER_SIZE + alloc_size + CANARY_SIZE;
        BlockHeader* block = reinterpret_cast<BlockHeader*>(std::malloc(total_size));
        block->magic = MAGIC_ALLOCATED;
        block->size = alloc_size;
        block->class_idx = -1;
        block->is_free = false;
        block->file = file;
        block->line = line;
        block->next_free = nullptr;
        *block->get_canary_ptr() = CANARY_VAL;
        
        {
            std::lock_guard<std::mutex> lk(g_active_blocks_mutex);
            g_active_blocks.push_back(block);
        }
        return block->get_user_ptr();
    }
    
    BlockHeader* block = nullptr;
    
    if (t_cache->free_lists[class_idx]) {
        block = t_cache->free_lists[class_idx];
        t_cache->free_lists[class_idx] = block->next_free;
    } else {
        std::lock_guard<std::mutex> lock(g_global_cache_mutex);
        if (!g_global_free_lists[class_idx]) {
            refill_global_cache(class_idx);
        }
        
        block = g_global_free_lists[class_idx];
        g_global_free_lists[class_idx] = block->next_free;
    }
    
    block->magic = MAGIC_ALLOCATED;
    block->is_free = false;
    block->file = file;
    block->line = line;
    block->next_free = nullptr;
    *block->get_canary_ptr() = CANARY_VAL;
    
    g_total_allocated += block->size;
    
#ifndef SKIP_LEAK_TRACKER
    {
        std::lock_guard<std::mutex> lk(g_active_blocks_mutex);
        g_active_blocks.push_back(block);
    }
#endif
    
    return block->get_user_ptr();
}

void slab_free(void* ptr, [[maybe_unused]] const char* file, [[maybe_unused]] int line) {
    if (!ptr) return;BlockHeader* block = reinterpret_cast<BlockHeader*>(static_cast<char*>(ptr) - HEADER_SIZE);

    if (block->magic == MAGIC_FREED) {
        std::cerr << "CRITICAL ERROR: Double free detected!\n";
        std::abort();
    }
    
    if (block->magic != MAGIC_ALLOCATED) {
        std::cerr << "CRITICAL ERROR: Memory block completely corrupted/invalidated!\n";
        std::abort();
    }
    
    if (*block->get_canary_ptr() != CANARY_VAL) {
        std::cerr << "CRITICAL ERROR: Buffer overflow! Canary overwritten!\n";
        std::abort();
    }
    
    block->magic = MAGIC_FREED;
    block->is_free = true;
    block->file = nullptr;
    block->line = 0;
    
#ifndef SKIP_LEAK_TRACKER
    {
        std::lock_guard<std::mutex> lk(g_active_blocks_mutex);
        for (auto it = g_active_blocks.begin(); it != g_active_blocks.end(); ++it) {
            if (*it == block) {
                g_active_blocks.erase(it);
                break;
            }
        }
    }
#endif
    
    if (!t_cache) {
        void* raw = std::malloc(sizeof(ThreadCache));
        t_cache = new (raw) ThreadCache();
    }

    int class_idx = block->class_idx;
    if (class_idx == -1) {
        std::free(block);
        return;
    }
    
    block->next_free = t_cache->free_lists[class_idx];
    t_cache->free_lists[class_idx] = block;
}

void slab_allocator_print_leaks() {
    std::lock_guard<std::mutex> lk(g_active_blocks_mutex);
    if (g_active_blocks.empty()) {
        std::cout << "[Slab Allocator] No memory leaks detected. Great job!\n";
        return;
    }
    
    std::cerr << "========================================================\n";
    std::cerr << "                  MEMORY LEAK REPORT                    \n";
    std::cerr << "========================================================\n";
    for (auto block : g_active_blocks) {
        std::cerr << "Leak detected: " << block->size << " bytes.\n"
                  << "  Allocated at: " << (block->file ? block->file : "Unknown") 
                  << ":" << block->line << "\n";
    }
    std::cerr << "========================================================\n";
}

// No global operator new overloads to avoid STL infinite recursions.
