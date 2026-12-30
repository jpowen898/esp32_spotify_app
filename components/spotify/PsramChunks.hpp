/**
 * @file PsramChunks.hpp
 * @brief Growable arrays and string stores built from fixed-size PSRAM chunks
 *
 * Data that grows with a playlist, such as the songs of the open playlist and their thumbnail
 * URLs, lives here rather than in scarce internal RAM. Growing never copies and never needs a
 * block larger than one chunk, and running out of PSRAM is reported instead of aborting.
 */
#ifndef __PSRAMCHUNKS_HPP__
#define __PSRAMCHUNKS_HPP__
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "esp_heap_caps.h"

/** Array of trivially copyable T, CHUNK elements to a PSRAM block. */
template <typename T, size_t CHUNK> class ChunkedArray
{
public:
    ChunkedArray()                               = default;
    ChunkedArray(const ChunkedArray&)            = delete;
    ChunkedArray& operator=(const ChunkedArray&) = delete;
    ~ChunkedArray()
    {
        clear();
    }
    /** Append value. Returns false, adding nothing, when PSRAM has no room for another chunk. */
    bool push_back(const T& value)
    {
        if (m_size == m_chunks.size() * CHUNK)
        {
            T* chunk = static_cast<T*>(
                heap_caps_malloc(CHUNK * sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (!chunk)
                return false;
            m_chunks.push_back(chunk);
        }
        m_chunks[m_size / CHUNK][m_size % CHUNK] = value;
        m_size++;
        return true;
    }
    void pop_back()
    {
        m_size -= m_size > 0 ? 1 : 0;
    }
    T& operator[](size_t index)
    {
        return m_chunks[index / CHUNK][index % CHUNK];
    }
    const T& operator[](size_t index) const
    {
        return m_chunks[index / CHUNK][index % CHUNK];
    }
    size_t size() const
    {
        return m_size;
    }
    bool empty() const
    {
        return m_size == 0;
    }
    /** Remove every element and give the memory back. */
    void clear()
    {
        for (T* chunk : m_chunks)
            heap_caps_free(chunk);
        std::vector<T*>().swap(m_chunks);
        m_size = 0;
    }
    size_t bytes() const
    {
        return m_chunks.size() * CHUNK * sizeof(T);
    }

private:
    std::vector<T*> m_chunks; ///< A handful of pointers, in ordinary memory
    size_t          m_size = 0;
};

/** NUL-terminated strings packed into PSRAM chunks, addressed by the handle add() gives. */
class PsramStrings
{
public:
    static constexpr size_t CHUNK_BYTES = 16 * 1024;
    static constexpr size_t MAX_LENGTH  = 1023; ///< Longer strings are cut at a UTF-8 boundary

    PsramStrings()                               = default;
    PsramStrings(const PsramStrings&)            = delete;
    PsramStrings& operator=(const PsramStrings&) = delete;
    ~PsramStrings()
    {
        clear();
    }
    /** Store text and set *at to its handle. Returns false when PSRAM has no room for a chunk. */
    bool add(const std::string& text, uint32_t* at)
    {
        size_t length = std::min(text.size(), MAX_LENGTH);
        while (length > 0 && length < text.size() && (text[length] & 0xC0) == 0x80)
            length--;
        if (m_chunks.empty() || m_used + length + 1 > CHUNK_BYTES)
        {
            char* chunk = static_cast<char*>(
                heap_caps_malloc(CHUNK_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (!chunk)
                return false;
            m_chunks.push_back(chunk);
            m_used = 0;
        }
        char* copy = m_chunks.back() + m_used;
        memcpy(copy, text.data(), length);
        copy[length] = '\0';
        *at          = (m_chunks.size() - 1) * CHUNK_BYTES + m_used;
        m_used += length + 1;
        return true;
    }
    const char* get(uint32_t at) const
    {
        return m_chunks[at / CHUNK_BYTES] + at % CHUNK_BYTES;
    }
    /** Forget every string and give the memory back. */
    void clear()
    {
        for (char* chunk : m_chunks)
            heap_caps_free(chunk);
        std::vector<char*>().swap(m_chunks);
        m_used = 0;
    }
    size_t bytes() const
    {
        return m_chunks.size() * CHUNK_BYTES;
    }

private:
    std::vector<char*> m_chunks;   ///< A handful of pointers, in ordinary memory
    size_t             m_used = 0; ///< Bytes taken in the last chunk
};
#endif // __PSRAMCHUNKS_HPP__
