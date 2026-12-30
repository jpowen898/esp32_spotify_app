/**
 * @file ui_wifi.c
 * @brief Wi-Fi network list and password keyboard layered on top of the SquareLine screens
 */

#include "ui_wifi.h"
#include <stdio.h>
#include <string.h>
#include "ui.h"
#include "ui_list.h"

#define MAX_SSID_LEN 32
#define MAX_PASSWORD_LEN 63
#define MAX_ROWS 16

// The keyboard is laid out for the round panel: every row is as wide as the circle allows at its
// height, which hidden keys at both ends of each row take care of.
#define KEYBOARD_WIDTH 340
#define KEYBOARD_HEIGHT 192
#define KEYBOARD_Y 26
#define PASSWORD_BOX_WIDTH 236
#define PASSWORD_BOX_HEIGHT 40
#define PASSWORD_BOX_Y -98
#define PROMPT_WIDTH 190
#define PROMPT_Y -140
#define KEY_SYMBOLS "#+="

#define SPACER(width) (LV_BTNMATRIX_CTRL_HIDDEN | (width))
#define LETTER(width) (LV_BTNMATRIX_CTRL_POPOVER | (width))
#define ACTION(width) (LV_KEYBOARD_CTRL_BTN_FLAGS | (width))

lv_obj_t* ui_Wifi_Screen          = NULL;
lv_obj_t* ui_Wifi_Container       = NULL;
lv_obj_t* ui_Wifi_Password_Screen = NULL;

static ui_wifi_callbacks_t s_callbacks;
static ui_list_t           s_list;
static lv_obj_t*           s_settings_value;
static lv_obj_t*           s_prompt;
static lv_obj_t*           s_password_box;
static lv_obj_t*           s_keyboard;
static char                s_ssids[MAX_ROWS][MAX_SSID_LEN + 1];
static ui_wifi_network_t   s_networks[MAX_ROWS]; ///< Rows shown; ssid points into s_ssids
static char                s_chosen_ssid[MAX_SSID_LEN + 1];
static lv_obj_t*           s_back_screen; ///< Where Back on the network list goes

// All four layouts share one control map: 10, 9 and 7 character keys, then the action row.
static const lv_btnmatrix_ctrl_t s_key_ctrl[] = {
    SPACER(1), LETTER(4), LETTER(4), LETTER(4), LETTER(4), LETTER(4), LETTER(4), LETTER(4),
    LETTER(4), LETTER(4), LETTER(4), SPACER(1), SPACER(3), LETTER(4), LETTER(4), LETTER(4),
    LETTER(4), LETTER(4), LETTER(4), LETTER(4), LETTER(4), LETTER(4), SPACER(3), SPACER(1),
    ACTION(6), LETTER(4), LETTER(4), LETTER(4), LETTER(4), LETTER(4), LETTER(4), LETTER(4),
    ACTION(6), SPACER(1), SPACER(5), ACTION(5), ACTION(6), 14,        ACTION(7), SPACER(5),
};

static const char* const s_keys_lower[] = {" ",
                                           "q",
                                           "w",
                                           "e",
                                           "r",
                                           "t",
                                           "y",
                                           "u",
                                           "i",
                                           "o",
                                           "p",
                                           " ",
                                           "\n",
                                           " ",
                                           "a",
                                           "s",
                                           "d",
                                           "f",
                                           "g",
                                           "h",
                                           "j",
                                           "k",
                                           "l",
                                           " ",
                                           "\n",
                                           " ",
                                           LV_SYMBOL_UP,
                                           "z",
                                           "x",
                                           "c",
                                           "v",
                                           "b",
                                           "n",
                                           "m",
                                           LV_SYMBOL_BACKSPACE,
                                           " ",
                                           "\n",
                                           " ",
                                           LV_SYMBOL_CLOSE,
                                           "1#",
                                           " ",
                                           LV_SYMBOL_OK,
                                           " ",
                                           ""};

static const char* const s_keys_upper[] = {" ",
                                           "Q",
                                           "W",
                                           "E",
                                           "R",
                                           "T",
                                           "Y",
                                           "U",
                                           "I",
                                           "O",
                                           "P",
                                           " ",
                                           "\n",
                                           " ",
                                           "A",
                                           "S",
                                           "D",
                                           "F",
                                           "G",
                                           "H",
                                           "J",
                                           "K",
                                           "L",
                                           " ",
                                           "\n",
                                           " ",
                                           LV_SYMBOL_DOWN,
                                           "Z",
                                           "X",
                                           "C",
                                           "V",
                                           "B",
                                           "N",
                                           "M",
                                           LV_SYMBOL_BACKSPACE,
                                           " ",
                                           "\n",
                                           " ",
                                           LV_SYMBOL_CLOSE,
                                           "1#",
                                           " ",
                                           LV_SYMBOL_OK,
                                           " ",
                                           ""};

static const char* const s_keys_digits[] = {" ",
                                            "1",
                                            "2",
                                            "3",
                                            "4",
                                            "5",
                                            "6",
                                            "7",
                                            "8",
                                            "9",
                                            "0",
                                            " ",
                                            "\n",
                                            " ",
                                            "@",
                                            "#",
                                            "$",
                                            "%",
                                            "&",
                                            "*",
                                            "-",
                                            "+",
                                            "=",
                                            " ",
                                            "\n",
                                            " ",
                                            KEY_SYMBOLS,
                                            "!",
                                            "\"",
                                            "'",
                                            ":",
                                            ";",
                                            "/",
                                            "?",
                                            LV_SYMBOL_BACKSPACE,
                                            " ",
                                            "\n",
                                            " ",
                                            LV_SYMBOL_CLOSE,
                                            "abc",
                                            " ",
                                            LV_SYMBOL_OK,
                                            " ",
                                            ""};

static const char* const s_keys_symbols[] = {" ",
                                             "(",
                                             ")",
                                             "[",
                                             "]",
                                             "{",
                                             "}",
                                             "<",
                                             ">",
                                             "^",
                                             "~",
                                             " ",
                                             "\n",
                                             " ",
                                             ",",
                                             ".",
                                             "_",
                                             "\\",
                                             "|",
                                             "`",
                                             "!",
                                             "?",
                                             "@",
                                             " ",
                                             "\n",
                                             " ",
                                             "1#",
                                             "-",
                                             "+",
                                             "=",
                                             "/",
                                             "*",
                                             "#",
                                             "$",
                                             LV_SYMBOL_BACKSPACE,
                                             " ",
                                             "\n",
                                             " ",
                                             LV_SYMBOL_CLOSE,
                                             "abc",
                                             " ",
                                             LV_SYMBOL_OK,
                                             " ",
                                             ""};

static void show_list(void)
{
    ui_screen_show(ui_Wifi_Screen);
}

static void open_list(lv_event_t* e)
{
    (void) e;
    ui_wifi_open(ui_Settings_Screen);
}

static void back_clicked(lv_event_t* e)
{
    (void) e;
    ui_screen_show(s_back_screen);
}

static void rescan_clicked(lv_event_t* e)
{
    (void) e;
    if (s_callbacks.scan)
        s_callbacks.scan();
}

static void network_clicked(lv_event_t* e)
{
    const ui_wifi_network_t* network = &s_networks[(int) (intptr_t) lv_event_get_user_data(e)];
    if (network->connected)
    {
        return;
    }
    if (network->secured && !network->known)
    {
        ui_wifi_ask_password(network->ssid);
    }
    else if (s_callbacks.connect)
    {
        s_callbacks.connect(network->ssid, network->known ? NULL : "");
    }
}

/// Adds the shift and second symbol page keys to what the stock keyboard handler understands.
static void key_pressed(lv_event_t* e)
{
    lv_obj_t*      keyboard = lv_event_get_target(e);
    const uint16_t key      = lv_btnmatrix_get_selected_btn(keyboard);
    const char*    text =
        key == LV_BTNMATRIX_BTN_NONE ? NULL : lv_btnmatrix_get_btn_text(keyboard, key);
    if (text == NULL)
        return;

    if (strcmp(text, LV_SYMBOL_UP) == 0)
        lv_keyboard_set_mode(keyboard, LV_KEYBOARD_MODE_TEXT_UPPER);
    else if (strcmp(text, LV_SYMBOL_DOWN) == 0)
        lv_keyboard_set_mode(keyboard, LV_KEYBOARD_MODE_TEXT_LOWER);
    else if (strcmp(text, KEY_SYMBOLS) == 0)
        lv_keyboard_set_mode(keyboard, LV_KEYBOARD_MODE_USER_1);
    else
        lv_keyboard_def_event_cb(e);
}

static void password_entered(lv_event_t* e)
{
    (void) e;
    if (lv_textarea_get_text(s_password_box)[0] == '\0')
        return;
    if (s_callbacks.connect)
        s_callbacks.connect(s_chosen_ssid, lv_textarea_get_text(s_password_box));
    lv_textarea_set_text(s_password_box, "");
    show_list();
}

static void password_cancelled(lv_event_t* e)
{
    (void) e;
    lv_textarea_set_text(s_password_box, "");
    show_list();
}

static void build_password_screen(void)
{
    ui_Wifi_Password_Screen = ui_screen_create();

    s_prompt = lv_label_create(ui_Wifi_Password_Screen);
    lv_obj_set_size(s_prompt, PROMPT_WIDTH, lv_font_get_line_height(&lv_font_montserrat_14));
    lv_obj_align(s_prompt, LV_ALIGN_CENTER, 0, PROMPT_Y);
    lv_label_set_long_mode(s_prompt, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_prompt, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_prompt, &lv_font_montserrat_14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_prompt, lv_color_hex(UI_COLOR_MUTED),
                                LV_PART_MAIN | LV_STATE_DEFAULT);

    // The password stays readable while it is typed: the keys are small and a typo is costly.
    s_password_box = lv_textarea_create(ui_Wifi_Password_Screen);
    lv_obj_set_size(s_password_box, PASSWORD_BOX_WIDTH, PASSWORD_BOX_HEIGHT);
    lv_obj_align(s_password_box, LV_ALIGN_CENTER, 0, PASSWORD_BOX_Y);
    lv_textarea_set_one_line(s_password_box, true);
    lv_textarea_set_max_length(s_password_box, MAX_PASSWORD_LEN);
    lv_textarea_set_placeholder_text(s_password_box, "Password");
    lv_obj_set_style_text_font(s_password_box, &lv_font_montserrat_16,
                               LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_state(s_password_box, LV_STATE_FOCUSED); // shows the cursor

    s_keyboard = lv_keyboard_create(ui_Wifi_Password_Screen);
    lv_obj_set_size(s_keyboard, KEYBOARD_WIDTH, KEYBOARD_HEIGHT);
    lv_obj_align(s_keyboard, LV_ALIGN_CENTER, 0, KEYBOARD_Y);
    lv_obj_set_style_bg_opa(s_keyboard, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_keyboard, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_gap(s_keyboard, 3, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_keyboard, &lv_font_montserrat_20,
                               LV_PART_ITEMS | LV_STATE_DEFAULT);
    lv_keyboard_set_map(s_keyboard, LV_KEYBOARD_MODE_TEXT_LOWER, (const char**) s_keys_lower,
                        s_key_ctrl);
    lv_keyboard_set_map(s_keyboard, LV_KEYBOARD_MODE_TEXT_UPPER, (const char**) s_keys_upper,
                        s_key_ctrl);
    lv_keyboard_set_map(s_keyboard, LV_KEYBOARD_MODE_SPECIAL, (const char**) s_keys_digits,
                        s_key_ctrl);
    lv_keyboard_set_map(s_keyboard, LV_KEYBOARD_MODE_USER_1, (const char**) s_keys_symbols,
                        s_key_ctrl);
    lv_keyboard_set_mode(s_keyboard, LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_keyboard_set_textarea(s_keyboard, s_password_box);
    lv_obj_remove_event_cb(s_keyboard, lv_keyboard_def_event_cb);
    lv_obj_add_event_cb(s_keyboard, key_pressed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_keyboard, password_entered, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(s_keyboard, password_cancelled, LV_EVENT_CANCEL, NULL);
}

void ui_wifi_init(const ui_wifi_callbacks_t* callbacks)
{
    s_callbacks      = *callbacks;
    s_back_screen    = ui_Settings_Screen;
    s_settings_value = ui_settings_add_entry("Wi-Fi", open_list);

    ui_list_create(&s_list, "Wi-Fi", back_clicked);
    ui_Wifi_Screen    = s_list.screen;
    ui_Wifi_Container = s_list.container;
    build_password_screen();
    ui_wifi_set_status("Not connected", "Not connected");
    ui_wifi_set_networks(NULL, 0, true);
}

void ui_wifi_open(lv_obj_t* back_screen)
{
    s_back_screen = back_screen;
    if (s_callbacks.scan)
        s_callbacks.scan();
    lv_obj_scroll_to_y(ui_Wifi_Container, 0, LV_ANIM_OFF);
    show_list();
}

void ui_wifi_set_status(const char* summary, const char* detail)
{
    lv_label_set_text(s_settings_value, summary);
    ui_list_set_note(&s_list, detail);
}

void ui_wifi_set_networks(const ui_wifi_network_t* networks, int count, bool scanning)
{
    char text[MAX_SSID_LEN + 24];
    ui_list_clear(&s_list);
    count = LV_MIN(count, MAX_ROWS);
    for (int i = 0; i < count; i++)
    {
        snprintf(s_ssids[i], sizeof(s_ssids[i]), "%s", networks[i].ssid);
        s_networks[i]      = networks[i];
        s_networks[i].ssid = s_ssids[i];
        snprintf(text, sizeof(text), "%s%s%s", networks[i].connected ? LV_SYMBOL_OK "  " : "",
                 s_ssids[i], networks[i].secured ? "" : "  (open)");
        ui_list_add_row(&s_list, text, networks[i].connected ? UI_COLOR_ACCENT : UI_COLOR_TEXT,
                        network_clicked, (void*) (intptr_t) i);
    }

    if (scanning)
        ui_list_add_row(&s_list, "Searching...", UI_COLOR_MUTED, NULL, NULL);
    else if (count == 0)
        ui_list_add_row(&s_list, "No networks found", UI_COLOR_MUTED, NULL, NULL);
    if (!scanning)
        ui_list_add_row(&s_list, LV_SYMBOL_REFRESH "  Search again", UI_COLOR_MUTED, rescan_clicked,
                        NULL);
}

void ui_wifi_ask_password(const char* ssid)
{
    snprintf(s_chosen_ssid, sizeof(s_chosen_ssid), "%s", ssid);
    lv_label_set_text(s_prompt, s_chosen_ssid);
    lv_textarea_set_text(s_password_box, "");
    lv_keyboard_set_mode(s_keyboard, LV_KEYBOARD_MODE_TEXT_LOWER);
    ui_screen_show(ui_Wifi_Password_Screen);
}
