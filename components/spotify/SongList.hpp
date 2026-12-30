/**
 * @file SongList.hpp
 * @brief The loaded songs of the open playlist, packed into PSRAM
 *
 * Spotify fills it a page at a time and the song list screen reads it back row by row as rows
 * scroll into view, so a playlist of thousands of songs costs about 100 bytes of PSRAM per song.
 */
#ifndef __SONGLIST_HPP__
#define __SONGLIST_HPP__
#include <PsramChunks.hpp>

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

    /** Add a song. Returns false, adding nothing, when PSRAM is full. */
    bool add(const std::string& name, const std::string& artist, const std::string& uri,
             int position)
    {
        Ref ref{0, 0, 0, position};
        return m_text.add(name, &ref.name) && m_text.add(artist, &ref.artist) &&
               m_text.add(uri, &ref.uri) && m_refs.push_back(ref);
    }
    /** Drop the last song; its text stays until clear(). */
    void removeLast()
    {
        m_refs.pop_back();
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
        m_refs.clear();
        m_text.clear();
    }
    /** PSRAM held, counting the unused end of the last chunks. */
    size_t bytes() const
    {
        return m_refs.bytes() + m_text.bytes();
    }

private:
    struct Ref
    {
        uint32_t name;
        uint32_t artist;
        uint32_t uri;
        int32_t  position;
    };
    ChunkedArray<Ref, 512> m_refs; ///< 8 KB chunks
    PsramStrings           m_text;
};
#endif // __SONGLIST_HPP__
