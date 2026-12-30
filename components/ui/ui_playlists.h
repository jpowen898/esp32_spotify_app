/**
 * @file ui_playlists.h
 * @brief Rows of the generated Playlists and PlayList screens
 *
 * Fills the playlist list and the song list of an open playlist, which SquareLine only provides
 * as empty containers. Songs arrive a page at a time: the song list asks for the next page when it
 * is scrolled near its last row, and reports which rows are on screen so their album thumbnails
 * can be loaded. Plain LVGL with no knowledge of Spotify; call everything with the LVGL lock held.
 */

#ifndef UI_PLAYLISTS_H
#define UI_PLAYLISTS_H

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define UI_THUMB_SIZE 40 ///< Side of a song thumbnail in pixels

    typedef struct
    {
        const char* name;
        const char* artist;
    } ui_song_row_t;

    typedef struct
    {
        void (*open_playlist)(int row); ///< A playlist row was tapped; the song list is cleared
        void (*play_song)(int row);     ///< A song row was tapped
        void (*queue_song)(int row);    ///< The add-to-queue button of a song row was tapped
        void (*load_more)(void);        ///< The song list was scrolled close to its last row
        /// The song rows on screen, plus a margin, are now first to last (inclusive).
        void (*visible_songs)(int first, int last);
        void (*play_playlist)(bool shuffle); ///< Play or Shuffle tapped; Now Playing is shown
        void (*queue_playlist)(void);        ///< The add-to-queue button of the playlist tapped
    } ui_playlists_callbacks_t;

    /** Restyle the generated screens and remove their sample rows. Call once, after ui_init(). */
    void ui_playlists_init(const ui_playlists_callbacks_t* callbacks);

    /** Replace the playlist rows with these names, reusing the rows that already exist. */
    void ui_playlists_set_rows(const char* const* names, int count);

    /** Open playlist row as if it were tapped. Returns false if there is no such row. */
    bool ui_playlists_open(int row);

    /** Show an empty song list titled title, as when a playlist is opened. */
    void ui_songs_clear(const char* title);

    /**
     * Add song rows to the end of the list. more says whether further pages exist, in which case
     * the list shows that it is loading and asks for them through load_more.
     */
    void ui_songs_append(const ui_song_row_t* rows, int count, bool more);

    /** Add song rows while a page is still going in: no change to the end of the list. */
    void ui_songs_add_rows(const ui_song_row_t* rows, int count);

    /** Show that the songs could not be loaded, and stop asking for more. */
    void ui_songs_set_failed(void);

    /** Show that the list stops at shown songs although the playlist has more. */
    void ui_songs_set_limited(int shown);

    /** Number of song rows in the list. */
    int ui_songs_count(void);

    /**
     * Show img as the thumbnail of a song row, or the placeholder when img is NULL. img must stay
     * valid until the row gets another thumbnail or the list is cleared.
     */
    void ui_songs_set_thumb(int row, const lv_img_dsc_t* img);

#ifdef __cplusplus
}
#endif

#endif // UI_PLAYLISTS_H
