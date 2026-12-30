/**
 * @file ui_playlists.h
 * @brief Rows of the generated Playlists and PlayList screens
 *
 * Fills the playlist list and the song list of an open playlist, which SquareLine only provides
 * as empty containers. Songs arrive a page at a time: the song list asks for the next page when it
 * is scrolled near its last row, and reports which rows are on screen so their album thumbnails
 * can be loaded. Only the rows on screen exist: as the list scrolls they are rebound to other
 * songs, whose text and thumbnail they fetch through get_song and get_thumb. Plain LVGL with no
 * knowledge of Spotify; call everything with the LVGL lock held.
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
        void (*playlists_shown)(void); ///< The Playlists screen was opened
        /// A playlist row was tapped and the song list cleared. Returns whether loading started.
        bool (*open_playlist)(int row);
        void (*play_song)(int row);  ///< A song row was tapped
        void (*queue_song)(int row); ///< The add-to-queue button of a song row was tapped
        /// The song list was scrolled close to its last row, or its retry footer tapped. Returns
        /// whether the next page was asked for.
        bool (*load_more)(void);
        /// The song rows on screen, plus a margin, are now first to last (inclusive).
        void (*visible_songs)(int first, int last);
        /// Play or Shuffle tapped. Returns whether playback starts; then Now Playing is shown.
        bool (*play_playlist)(bool shuffle);
        void (*queue_playlist)(void); ///< The add-to-queue button of the playlist tapped
        /// Fill row with the text of song index; the strings are copied before the next call.
        bool (*get_song)(int index, ui_song_row_t* row);
        /// The thumbnail of song index, or NULL for the placeholder.
        const lv_img_dsc_t* (*get_thumb)(int index);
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
     * Add count songs to the end of the list; get_song must know them by now. more says whether
     * further pages exist, in which case the list shows that it is loading and asks for them
     * through load_more.
     */
    void ui_songs_append(int count, bool more);

    /** Show that the songs could not be loaded; tapping the footer asks for them again. */
    void ui_songs_set_failed(void);

    /** Show that the list stops at shown songs although the playlist has more. */
    void ui_songs_set_limited(int shown);

    /** Number of song rows in the list. */
    int ui_songs_count(void);

    /**
     * Show img as the thumbnail of song row, or the placeholder when img is NULL, if that row is on
     * screen; get_thumb supplies it when the row scrolls into view later. img must stay valid
     * until the row gets another thumbnail or the list is cleared.
     */
    void ui_songs_set_thumb(int row, const lv_img_dsc_t* img);

    /** The row object showing song row, or NULL when that row is not on screen. For tests. */
    lv_obj_t* ui_songs_row(int row);

    /** Tap song row as a finger would. Returns false when that row is not on screen. */
    bool ui_songs_tap(int row);

    /** The title song row shows, or NULL when that row is not on screen. For tests. */
    const char* ui_songs_title(int row);

#ifdef __cplusplus
}
#endif

#endif // UI_PLAYLISTS_H
