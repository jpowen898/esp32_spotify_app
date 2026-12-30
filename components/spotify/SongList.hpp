/**
 * @file SongList.hpp
 * @brief The loaded songs of the open playlist, packed into PSRAM
 *
 * Spotify fills it a page at a time and the song list screen reads it back row by row as rows
 * scroll into view, so a playlist of thousands of songs costs about 100 bytes of PSRAM per song.
 */
#ifndef __SONGLIST_HPP__
#define __SONGLIST_HPP__
#include <PsramAllocator.hpp>

class SongList
{
public:
    /** One song. The pointers stay valid until the next add() or clear(). */
    struct Song
    {
        const char* name;
        const char* artist;
        const char* uri;
        int         position; ///< Index in a playlist, counting removed tracks; -1 elsewhere
    };

    void add(const std::string& name, const std::string& artist, const std::string& uri,
             int position)
    {
        m_refs.push_back({m_text.add(name), m_text.add(artist), m_text.add(uri), position});
    }
    Song operator[](size_t index) const
    {
        const Ref& ref = m_refs[index];
        return {m_text.get(ref.name), m_text.get(ref.artist), m_text.get(ref.uri), ref.position};
    }
    size_t size() const
    {
        return m_refs.size();
    }
    bool empty() const
    {
        return m_refs.empty();
    }
    /** Forget every song and give the memory back. */
    void clear()
    {
        std::vector<Ref, PsramAllocator<Ref>>().swap(m_refs);
        m_text.clear();
    }
    /** PSRAM held, counting room reserved for songs not yet added. */
    size_t bytes() const
    {
        return m_refs.capacity() * sizeof(Ref) + m_text.capacity();
    }

private:
    struct Ref
    {
        uint32_t name;
        uint32_t artist;
        uint32_t uri;
        int32_t  position;
    };
    std::vector<Ref, PsramAllocator<Ref>> m_refs;
    PsramStrings                          m_text;
};
#endif // __SONGLIST_HPP__
