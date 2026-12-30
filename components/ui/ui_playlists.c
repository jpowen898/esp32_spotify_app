/**
 * @file ui_playlists.c
 * @brief Rows of the generated Playlists and PlayList screens
 */

#include "ui_playlists.h"
#include <stdint.h>
#include "ui.h"
#include "ui_list.h"

#define ROW_WIDTH 360
#define PLAYLIST_ROW_HEIGHT 50
#define PLAYLIST_LABEL_WIDTH 280
#define SONG_ROW_HEIGHT 50
#define SONG_ROW_PAD_LEFT 42 // keeps the thumbnail inside the round panel near the list's centre
#define SONG_ROW_GAP 8
#define SONG_LABEL_WIDTH 182
#define QUEUE_BTN_WIDTH 50
#define QUEUE_BTN_HEIGHT 40
#define TITLE_WIDTH 300
#define LIST_TOP_PAD 80 // keeps the title clear of the back button
#define LIST_BOTTOM_PAD 100
#define FIRST_PLAYLIST_CHILD 1              // child 0 of the playlists container is the title panel
#define FIRST_SONG_CHILD 1                  // child 0 of the songs container is the title panel
#define LOAD_AHEAD_PX (8 * SONG_ROW_HEIGHT) // ask for the next page this close to the end
#define THUMB_MARGIN_ROWS 2 // thumbnails also load for this many rows above and below the screen
#define ROW_BORDER_COLOR 0x413C3C
#define THUMB_PLACEHOLDER_COLOR 0x2A2828

static ui_playlists_callbacks_t s_callbacks;
static int                      s_playlist_count;
static int                      s_song_count;
static lv_obj_t*                s_songs_footer; // last child of the songs container
static bool                     s_more;         // further song pages exist
static bool                     s_more_asked;   // load_more was called for the current end
static bool                     s_failed;       // the footer offers to load the songs again
static int                      s_visible_first = -1;
static int                      s_visible_last  = -1;

// Shared styles: rows are added a page at a time, and local styles make each row ~8 ms slower.
static lv_style_t s_row_style;
static lv_style_t s_row_pressed_style;
static lv_style_t s_playlist_row_style;
static lv_style_t s_playlist_label_style;
static lv_style_t s_song_row_style;
static lv_style_t s_thumb_style;
static lv_style_t s_labels_style;
static lv_style_t s_song_label_style;
static lv_style_t s_artist_label_style;
static lv_style_t s_queue_style;
static lv_style_t s_queue_pressed_style;

static void init_styles(void)
{
    lv_style_init(&s_row_style);
    lv_style_set_width(&s_row_style, ROW_WIDTH);
    lv_style_set_bg_opa(&s_row_style, LV_OPA_TRANSP);
    lv_style_set_border_color(&s_row_style, lv_color_hex(ROW_BORDER_COLOR));
    lv_style_set_border_opa(&s_row_style, 150);

    lv_style_init(&s_row_pressed_style);
    lv_style_set_bg_color(&s_row_pressed_style, lv_color_hex(0xFFFFFF));
    lv_style_set_bg_opa(&s_row_pressed_style, 150);

    lv_style_init(&s_playlist_row_style);
    lv_style_set_height(&s_playlist_row_style, PLAYLIST_ROW_HEIGHT);

    lv_style_init(&s_playlist_label_style);
    lv_style_set_width(&s_playlist_label_style, PLAYLIST_LABEL_WIDTH);
    lv_style_set_height(&s_playlist_label_style, lv_font_get_line_height(&lv_font_montserrat_20));
    lv_style_set_align(&s_playlist_label_style, LV_ALIGN_CENTER);
    lv_style_set_text_align(&s_playlist_label_style, LV_TEXT_ALIGN_CENTER);
    lv_style_set_text_font(&s_playlist_label_style, &lv_font_montserrat_20);

    lv_style_init(&s_song_row_style);
    lv_style_set_height(&s_song_row_style, SONG_ROW_HEIGHT);
    lv_style_set_layout(&s_song_row_style, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(&s_song_row_style, LV_FLEX_FLOW_ROW);
    lv_style_set_flex_main_place(&s_song_row_style, LV_FLEX_ALIGN_START);
    lv_style_set_flex_cross_place(&s_song_row_style, LV_FLEX_ALIGN_CENTER);
    lv_style_set_flex_track_place(&s_song_row_style, LV_FLEX_ALIGN_CENTER);
    lv_style_set_pad_left(&s_song_row_style, SONG_ROW_PAD_LEFT);
    lv_style_set_pad_right(&s_song_row_style, 0);
    lv_style_set_pad_ver(&s_song_row_style, 0);
    lv_style_set_pad_column(&s_song_row_style, SONG_ROW_GAP);

    lv_style_init(&s_thumb_style);
    lv_style_set_width(&s_thumb_style, UI_THUMB_SIZE);
    lv_style_set_height(&s_thumb_style, UI_THUMB_SIZE);
    lv_style_set_radius(&s_thumb_style, 4);
    lv_style_set_clip_corner(&s_thumb_style, true);
    lv_style_set_bg_color(&s_thumb_style, lv_color_hex(THUMB_PLACEHOLDER_COLOR));
    lv_style_set_bg_opa(&s_thumb_style, LV_OPA_COVER);

    lv_style_init(&s_labels_style);
    lv_style_set_width(&s_labels_style, SONG_LABEL_WIDTH);
    lv_style_set_height(&s_labels_style, LV_SIZE_CONTENT);
    lv_style_set_layout(&s_labels_style, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(&s_labels_style, LV_FLEX_FLOW_COLUMN);

    lv_style_init(&s_song_label_style);
    lv_style_set_width(&s_song_label_style, SONG_LABEL_WIDTH);
    lv_style_set_height(&s_song_label_style, lv_font_get_line_height(&lv_font_montserrat_16));
    lv_style_set_text_font(&s_song_label_style, &lv_font_montserrat_16);

    lv_style_init(&s_artist_label_style);
    lv_style_set_width(&s_artist_label_style, SONG_LABEL_WIDTH);
    lv_style_set_height(&s_artist_label_style, lv_font_get_line_height(&lv_font_montserrat_12));
    lv_style_set_text_font(&s_artist_label_style, &lv_font_montserrat_12);
    lv_style_set_text_color(&s_artist_label_style, lv_color_hex(UI_COLOR_MUTED));

    lv_style_init(&s_queue_style);
    lv_style_set_width(&s_queue_style, QUEUE_BTN_WIDTH);
    lv_style_set_height(&s_queue_style, QUEUE_BTN_HEIGHT);
    lv_style_set_shadow_width(&s_queue_style, 0);
    lv_style_set_bg_opa(&s_queue_style, LV_OPA_TRANSP);
    lv_style_set_bg_img_src(&s_queue_style,
                            &ui_img_playlist_add_40dp_e3e3e3_fill0_wght400_grad0_opsz40_png);

    lv_style_init(&s_queue_pressed_style);
    lv_style_set_bg_color(&s_queue_pressed_style, lv_color_hex(0xFFFFFF));
    lv_style_set_bg_opa(&s_queue_pressed_style, 150);
}

/// Restyle a generated list container so rows stack from the top below the back button.
static void restyle_container(lv_obj_t* container)
{
    lv_obj_set_flex_align(container, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_top(container, LIST_TOP_PAD, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(container, LIST_BOTTOM_PAD, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scroll_snap_y(container, LV_SCROLL_SNAP_NONE);
    lv_obj_scroll_to_y(container, 0, LV_ANIM_OFF);
}

static lv_obj_t* create_row(lv_obj_t* parent, lv_style_t* style)
{
    lv_obj_t* row = lv_obj_create(parent);
    lv_obj_add_style(row, &s_row_style, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(row, style, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(row, &s_row_pressed_style, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    return row;
}

static void playlist_clicked(lv_event_t* e)
{
    const int row   = (int) (intptr_t) lv_event_get_user_data(e);
    lv_obj_t* label = lv_obj_get_child(lv_event_get_target(e), 0);
    ui_songs_clear(lv_label_get_text(label));
    if (s_callbacks.open_playlist && !s_callbacks.open_playlist(row))
        ui_songs_set_failed();
    ui_screen_show(ui_PlayList_Screen);
}

static void song_clicked(lv_event_t* e)
{
    if (s_callbacks.play_song)
        s_callbacks.play_song((int) (intptr_t) lv_event_get_user_data(e));
}

static void play_playlist_clicked(lv_event_t* e)
{
    if (s_callbacks.play_playlist &&
        s_callbacks.play_playlist(lv_event_get_target(e) == ui_Shuffle_Playlist_Btn))
        ui_screen_show(ui_Now_Playing_Screen);
}

static void playlists_loaded(lv_event_t* e)
{
    (void) e;
    if (s_callbacks.playlists_shown)
        s_callbacks.playlists_shown();
}

static void queue_playlist_clicked(lv_event_t* e)
{
    (void) e;
    if (s_callbacks.queue_playlist)
        s_callbacks.queue_playlist();
}

static void queue_clicked(lv_event_t* e)
{
    if (s_callbacks.queue_song)
        s_callbacks.queue_song((int) (intptr_t) lv_event_get_user_data(e));
}

/// Report the rows on screen, and when ask_more is set ask for the next page if the end is near.
static void check_songs_window(bool ask_more)
{
    if (s_song_count == 0)
        return;

    lv_obj_t*        container = ui_Songs_Container;
    const lv_coord_t first_y   = lv_obj_get_y(lv_obj_get_child(container, FIRST_SONG_CHILD));
    const lv_coord_t pitch = SONG_ROW_HEIGHT + lv_obj_get_style_pad_row(container, LV_PART_MAIN);
    const lv_coord_t view_top =
        lv_obj_get_scroll_y(container) - lv_obj_get_style_pad_top(container, LV_PART_MAIN);
    const lv_coord_t view_bottom = view_top + lv_obj_get_height(container);

    int first = (view_top - first_y) / pitch - THUMB_MARGIN_ROWS;
    int last  = (view_bottom - first_y) / pitch + THUMB_MARGIN_ROWS;
    first     = LV_CLAMP(0, first, s_song_count - 1);
    last      = LV_CLAMP(0, last, s_song_count - 1);
    if ((first != s_visible_first || last != s_visible_last) && s_callbacks.visible_songs)
    {
        s_visible_first = first;
        s_visible_last  = last;
        s_callbacks.visible_songs(first, last);
    }

    if (ask_more && s_more && !s_more_asked && lv_obj_get_scroll_bottom(container) < LOAD_AHEAD_PX)
        s_more_asked = s_callbacks.load_more && s_callbacks.load_more();
}

static void songs_scrolled(lv_event_t* e)
{
    (void) e;
    check_songs_window(true);
}

static void set_footer(const char* text);

static void footer_clicked(lv_event_t* e)
{
    (void) e;
    if (!s_failed || !s_callbacks.load_more || !s_callbacks.load_more())
        return;
    s_failed     = false;
    s_more_asked = true;
    lv_obj_clear_flag(s_songs_footer, LV_OBJ_FLAG_CLICKABLE);
    set_footer("Loading...");
}

static void set_footer(const char* text)
{
    if (text == NULL)
    {
        lv_obj_add_flag(s_songs_footer, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_label_set_text(s_songs_footer, text);
    lv_obj_clear_flag(s_songs_footer, LV_OBJ_FLAG_HIDDEN);
}

void ui_playlists_init(const ui_playlists_callbacks_t* callbacks)
{
    s_callbacks = *callbacks;
    init_styles();

    lv_obj_remove_event_cb(ui_Playlist_Panel, ui_event_Playlist_Panel);
    lv_obj_del(ui_Playlist_Panel);
    lv_obj_del(ui_Playlist_Item_Panel);
    ui_Playlist_Panel      = NULL;
    ui_Playlist_Item_Panel = NULL;

    restyle_container(ui_Playlists_Container);
    restyle_container(ui_Songs_Container);
    lv_obj_set_size(ui_Playlist_Title_Name_Label, TITLE_WIDTH,
                    lv_font_get_line_height(&lv_font_montserrat_26));
    lv_label_set_long_mode(ui_Playlist_Title_Name_Label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(ui_Playlist_Title_Name_Label, LV_TEXT_ALIGN_CENTER,
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(ui_Songs_Container, songs_scrolled, LV_EVENT_SCROLL, NULL);
    lv_obj_add_event_cb(ui_Play_Playlist_Btn, play_playlist_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_Shuffle_Playlist_Btn, play_playlist_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_Queue_Playlist_Btn, queue_playlist_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_Playlists_Screen, playlists_loaded, LV_EVENT_SCREEN_LOADED, NULL);

    s_songs_footer = lv_label_create(ui_Songs_Container);
    lv_obj_set_width(s_songs_footer, PLAYLIST_LABEL_WIDTH);
    lv_obj_set_style_pad_ver(s_songs_footer, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(s_songs_footer, LV_TEXT_ALIGN_CENTER,
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_songs_footer, &lv_font_montserrat_16,
                               LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_songs_footer, lv_color_hex(UI_COLOR_MUTED),
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(s_songs_footer, footer_clicked, LV_EVENT_CLICKED, NULL);
    set_footer(NULL);
}

void ui_playlists_set_rows(const char* const* names, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (i < s_playlist_count)
        {
            lv_obj_t* row = lv_obj_get_child(ui_Playlists_Container, FIRST_PLAYLIST_CHILD + i);
            lv_label_set_text(lv_obj_get_child(row, 0), names[i]);
            continue;
        }

        lv_obj_t* row = create_row(ui_Playlists_Container, &s_playlist_row_style);
        lv_obj_add_event_cb(row, playlist_clicked, LV_EVENT_CLICKED, (void*) (intptr_t) i);

        lv_obj_t* label = lv_label_create(row);
        lv_obj_add_style(label, &s_playlist_label_style, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_label_set_text(label, names[i]);
    }
    while (s_playlist_count > count)
    {
        s_playlist_count--;
        lv_obj_del(
            lv_obj_get_child(ui_Playlists_Container, FIRST_PLAYLIST_CHILD + s_playlist_count));
    }
    s_playlist_count = LV_MAX(s_playlist_count, count);
}

bool ui_playlists_open(int row)
{
    if (row < 0 || row >= s_playlist_count)
        return false;
    lv_event_send(lv_obj_get_child(ui_Playlists_Container, FIRST_PLAYLIST_CHILD + row),
                  LV_EVENT_CLICKED, NULL);
    return true;
}

void ui_songs_clear(const char* title)
{
    lv_label_set_text(ui_Playlist_Title_Name_Label, title);
    while (s_song_count > 0)
    {
        s_song_count--;
        lv_obj_del(lv_obj_get_child(ui_Songs_Container, FIRST_SONG_CHILD + s_song_count));
    }
    s_more       = true;
    s_more_asked = true; // the first page is requested by whoever opened the playlist
    s_failed     = false;
    lv_obj_clear_flag(s_songs_footer, LV_OBJ_FLAG_CLICKABLE);
    s_visible_first = -1;
    s_visible_last  = -1;
    set_footer("Loading...");
    lv_obj_scroll_to_y(ui_Songs_Container, 0, LV_ANIM_OFF);
}

void ui_songs_add_rows(const ui_song_row_t* rows, int count)
{
    for (int i = 0; i < count; i++)
    {
        const int index = s_song_count + i;
        lv_obj_t* row   = create_row(ui_Songs_Container, &s_song_row_style);
        lv_obj_add_event_cb(row, song_clicked, LV_EVENT_CLICKED, (void*) (intptr_t) index);

        lv_obj_t* thumb = lv_img_create(row);
        lv_obj_add_style(thumb, &s_thumb_style, LV_PART_MAIN | LV_STATE_DEFAULT);

        lv_obj_t* labels = lv_obj_create(row);
        lv_obj_remove_style_all(labels);
        lv_obj_add_style(labels, &s_labels_style, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_clear_flag(labels, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* song = lv_label_create(labels);
        lv_obj_add_style(song, &s_song_label_style, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_label_set_long_mode(song, LV_LABEL_LONG_DOT);
        lv_label_set_text(song, rows[i].name);

        lv_obj_t* artist = lv_label_create(labels);
        lv_obj_add_style(artist, &s_artist_label_style, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_label_set_long_mode(artist, LV_LABEL_LONG_DOT);
        lv_label_set_text(artist, rows[i].artist);

        lv_obj_t* queue = lv_btn_create(row);
        lv_obj_add_style(queue, &s_queue_style, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_add_style(queue, &s_queue_pressed_style, LV_PART_MAIN | LV_STATE_PRESSED);
        lv_obj_clear_flag(queue, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(queue, queue_clicked, LV_EVENT_CLICKED, (void*) (intptr_t) index);
    }
    s_song_count += count;
    lv_obj_move_foreground(s_songs_footer);
    lv_obj_update_layout(ui_Songs_Container);
    check_songs_window(false);
}

void ui_songs_append(const ui_song_row_t* rows, int count, bool more)
{
    s_more       = more;
    s_more_asked = false;
    s_failed     = false;
    lv_obj_clear_flag(s_songs_footer, LV_OBJ_FLAG_CLICKABLE);
    set_footer(more ? "Loading..." : (s_song_count + count == 0 ? "No songs" : NULL));
    ui_songs_add_rows(rows, count);
    check_songs_window(true);
}

void ui_songs_set_failed(void)
{
    s_more_asked = true; // scrolling does not retry; the footer does
    s_failed     = true;
    lv_obj_add_flag(s_songs_footer, LV_OBJ_FLAG_CLICKABLE);
    set_footer(s_song_count == 0 ? "Could not load the songs\nTap to try again"
                                 : "Could not load more songs\nTap to try again");
}

void ui_songs_set_limited(int shown)
{
    static char text[48];
    s_more = false;
    lv_snprintf(text, sizeof(text), "First %d songs shown", shown);
    set_footer(text);
}

int ui_songs_count(void)
{
    return s_song_count;
}

void ui_songs_set_thumb(int row, const lv_img_dsc_t* img)
{
    // A NULL source keeps the image's size and draws LVGL's "No data" box; a transparent image of
    // the same size leaves the placeholder background showing instead.
    static const uint8_t      clear_pixels[(UI_THUMB_SIZE + 7) / 8 * UI_THUMB_SIZE];
    static const lv_img_dsc_t placeholder = {
        .header    = {.cf = LV_IMG_CF_ALPHA_1BIT, .w = UI_THUMB_SIZE, .h = UI_THUMB_SIZE},
        .data_size = sizeof(clear_pixels),
        .data      = clear_pixels,
    };
    if (row < 0 || row >= s_song_count)
        return;
    lv_obj_t* thumb =
        lv_obj_get_child(lv_obj_get_child(ui_Songs_Container, FIRST_SONG_CHILD + row), 0);
    lv_img_set_src(thumb, img ? img : &placeholder); // the style's fixed size wins
}
