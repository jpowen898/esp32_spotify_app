/**
 * @file PsramAllocator.hpp
 * @brief Standard containers whose storage lives in PSRAM
 *
 * Small allocations prefer scarce internal RAM, so data that grows with a playlist, such as the
 * songs of an open playlist and their thumbnail URLs, is kept in PSRAM through these instead.
 */
#ifndef __PSRAMALLOCATOR_HPP__
#define __PSRAMALLOCATOR_HPP__
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>
#include "esp_heap_caps.h"

/** Allocator for standard containers that takes PSRAM first and internal RAM only when it is full. */
template <typename T> struct PsramAllocator
{
    using value_type = T;
    PsramAllocator() = default;
    template <typename U> PsramAllocator(const PsramAllocator<U>&) {}
    T* allocate(std::size_t n)
    {
        void* p = heap_caps_malloc_prefer(n * sizeof(T), 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT,
                                          MALLOC_CAP_DEFAULT);
        if (!p)
            abort(); // what operator new does with exceptions off
        return static_cast<T*>(p);
    }
    void deallocate(T* p, std::size_t)
    {
        heap_caps_free(p);
    }
};
template <typename T, typename U>
bool operator==(const PsramAllocator<T>&, const PsramAllocator<U>&)
{
    return true;
}
template <typename T, typename U>
bool operator!=(const PsramAllocator<T>&, const PsramAllocator<U>&)
{
    return false;
}

/** NUL-terminated strings packed into one PSRAM buffer, addressed by the offset add() returns. */
class PsramStrings
{
public:
    uint32_t add(const std::string& text)
    {
        const uint32_t at = m_text.size();
        m_text.insert(m_text.end(), text.begin(), text.end());
        m_text.push_back('\0');
        return at;
    }
    const char* get(uint32_t at) const
    {
        return &m_text[at];
    }
    /** Forget every string and give the memory back. */
    void clear()
    {
        std::vector<char, PsramAllocator<char>>().swap(m_text);
    }
    size_t capacity() const
    {
        return m_text.capacity();
    }

private:
    std::vector<char, PsramAllocator<char>> m_text;
};
#endif // __PSRAMALLOCATOR_HPP__
