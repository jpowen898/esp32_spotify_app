/**
 * @file ui_accounts.c
 * @brief Account list, link QR code and removal prompt layered on top of the SquareLine screens
 */

#include "ui_accounts.h"
#include <stdio.h>
#include <string.h>
#include "ui.h"
#include "ui_list.h"

#define MAX_ROWS 8
#define MAX_NAME_LEN 63

// 25 modules of 6 px: the size of the QR code that holds "http://" and an IPv4 address.
#define QR_SIZE 150
#define QR_QUIET_ZONE 18
#define QR_Y -8
#define LINK_MESSAGE_WIDTH 250
#define LINK_MESSAGE_Y 108
#define PROMPT_WIDTH 250
#define PROMPT_Y -40
#define BUTTON_WIDTH 124
#define BUTTON_HEIGHT 56
#define BUTTON_X 70
#define BUTTON_Y 50
#define COLOR_REMOVE 0xC0392B
#define COLOR_CANCEL 0x3A3A3A

lv_obj_t* ui_Accounts_Screen       = NULL;
lv_obj_t* ui_Accounts_Container    = NULL;
lv_obj_t* ui_Account_Link_Screen   = NULL;
lv_obj_t* ui_Account_Remove_Screen = NULL;

static ui_accounts_callbacks_t s_callbacks;
static ui_list_t               s_list;
static lv_obj_t*               s_settings_value;
static lv_obj_t*               s_qr;
static lv_obj_t*               s_link_message;
static lv_obj_t*               s_remove_prompt;
static char                    s_names[MAX_ROWS][MAX_NAME_LEN + 1];
static int                     s_slots[MAX_ROWS];
static int                     s_remove_slot;
static bool                    s_held; ///< The press in progress already opened the prompt

static void show_list(void)
{
    ui_screen_show(ui_Accounts_Screen);
}

static void open_list(lv_event_t* e)
{
    (void) e;
    lv_obj_scroll_to_y(ui_Accounts_Container, 0, LV_ANIM_OFF);
    show_list();
}

static void back_to_settings(lv_event_t* e)
{
    (void) e;
    ui_screen_show(ui_Settings_Screen);
}

static void account_pressed(lv_event_t* e)
{
    (void) e;
    s_held = false;
}

static void account_held(lv_event_t* e)
{
    const int row = (int) (intptr_t) lv_event_get_user_data(e);
    s_held        = true;
    ui_accounts_ask_remove(s_slots[row], s_names[row]);
}

static void account_clicked(lv_event_t* e)
{
    const int row = (int) (intptr_t) lv_event_get_user_data(e);
    // Releasing a hold also counts as a click.
    if (!s_held && s_callbacks.select)
        s_callbacks.select(s_slots[row]);
}

static void add_clicked(lv_event_t* e)
{
    (void) e;
    ui_accounts_set_link(NULL, "Starting...");
    if (s_callbacks.link_start)
        s_callbacks.link_start();
    ui_screen_show(ui_Account_Link_Screen);
}

static void link_back_clicked(lv_event_t* e)
{
    (void) e;
    if (s_callbacks.link_stop)
        s_callbacks.link_stop();
    show_list();
}

static void remove_confirmed(lv_event_t* e)
{
    (void) e;
    if (s_callbacks.remove)
        s_callbacks.remove(s_remove_slot);
    show_list();
}

static void remove_cancelled(lv_event_t* e)
{
    (void) e;
    show_list();
}

static lv_obj_t* wrapped_label_create(lv_obj_t* screen, lv_coord_t width, lv_coord_t y,
                                      const lv_font_t* font, uint32_t color)
{
    lv_obj_t* label = lv_label_create(screen);
    lv_obj_set_width(label, width);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, y);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN | LV_STATE_DEFAULT);
    return label;
}

static void button_create(lv_obj_t* screen, const char* text, lv_coord_t x, uint32_t color,
                          lv_event_cb_t clicked_cb)
{
    lv_obj_t* button = lv_btn_create(screen);
    lv_obj_set_size(button, BUTTON_WIDTH, BUTTON_HEIGHT);
    lv_obj_align(button, LV_ALIGN_CENTER, x, BUTTON_Y);
    lv_obj_set_style_bg_color(button, lv_color_hex(color), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(button, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(button, clicked_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, LV_PART_MAIN | LV_STATE_DEFAULT);
}

static void build_link_screen(void)
{
    ui_Account_Link_Screen = ui_screen_create();
    ui_back_button_create(ui_Account_Link_Screen, link_back_clicked);

    // The white border is the quiet zone a QR code needs around it to be readable.
    s_qr = lv_qrcode_create(ui_Account_Link_Screen, QR_SIZE, lv_color_black(), lv_color_white());
    lv_obj_align(s_qr, LV_ALIGN_CENTER, 0, QR_Y);
    lv_obj_set_style_border_color(s_qr, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_qr, QR_QUIET_ZONE, LV_PART_MAIN | LV_STATE_DEFAULT);

    s_link_message = wrapped_label_create(ui_Account_Link_Screen, LINK_MESSAGE_WIDTH,
                                          LINK_MESSAGE_Y, &lv_font_montserrat_14, UI_COLOR_TEXT);
}

static void build_remove_screen(void)
{
    ui_Account_Remove_Screen = ui_screen_create();
    s_remove_prompt = wrapped_label_create(ui_Account_Remove_Screen, PROMPT_WIDTH, PROMPT_Y,
                                           &lv_font_montserrat_20, UI_COLOR_TEXT);
    button_create(ui_Account_Remove_Screen, "Cancel", -BUTTON_X, COLOR_CANCEL, remove_cancelled);
    button_create(ui_Account_Remove_Screen, "Remove", BUTTON_X, COLOR_REMOVE, remove_confirmed);
}

void ui_accounts_init(const ui_accounts_callbacks_t* callbacks)
{
    s_callbacks      = *callbacks;
    s_settings_value = ui_settings_add_entry("Accounts", open_list);

    ui_list_create(&s_list, "Accounts", back_to_settings);
    ui_Accounts_Screen    = s_list.screen;
    ui_Accounts_Container = s_list.container;
    build_link_screen();
    build_remove_screen();
    ui_accounts_set_rows(NULL, 0);
    ui_accounts_set_link(NULL, "");
}

void ui_accounts_set_rows(const ui_account_t* accounts, int count)
{
    char text[MAX_NAME_LEN + 8];
    ui_list_clear(&s_list);
    count = LV_MIN(count, MAX_ROWS);
    lv_label_set_text(s_settings_value, "No account");
    for (int i = 0; i < count; i++)
    {
        snprintf(s_names[i], sizeof(s_names[i]), "%s", accounts[i].name);
        s_slots[i] = accounts[i].slot;
        snprintf(text, sizeof(text), "%s%s", accounts[i].active ? LV_SYMBOL_OK "  " : "",
                 s_names[i]);
        lv_obj_t* row =
            ui_list_add_row(&s_list, text, accounts[i].active ? UI_COLOR_ACCENT : UI_COLOR_TEXT,
                            account_clicked, (void*) (intptr_t) i);
        lv_obj_add_event_cb(row, account_pressed, LV_EVENT_PRESSED, NULL);
        lv_obj_add_event_cb(row, account_held, LV_EVENT_LONG_PRESSED, (void*) (intptr_t) i);
        if (accounts[i].active)
            lv_label_set_text(s_settings_value, s_names[i]);
    }
    ui_list_add_row(&s_list, LV_SYMBOL_PLUS "  Add account", UI_COLOR_MUTED, add_clicked, NULL);
    ui_list_set_note(&s_list, count > 0 ? "Tap to switch, hold to remove" : "No accounts linked");
}

void ui_accounts_set_link(const char* url, const char* message)
{
    if (url != NULL && lv_qrcode_update(s_qr, url, strlen(url)) == LV_RES_OK)
        lv_obj_clear_flag(s_qr, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(s_qr, LV_OBJ_FLAG_HIDDEN);

    // Without a QR code the message is all there is, so it moves to the middle.
    const bool qr_shown = !lv_obj_has_flag(s_qr, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_link_message, message);
    lv_obj_align(s_link_message, LV_ALIGN_CENTER, 0, qr_shown ? LINK_MESSAGE_Y : 0);
    lv_obj_set_style_text_font(s_link_message,
                               qr_shown ? &lv_font_montserrat_14 : &lv_font_montserrat_20,
                               LV_PART_MAIN | LV_STATE_DEFAULT);
}

void ui_accounts_link_finished(void)
{
    if (lv_scr_act() == ui_Account_Link_Screen)
        show_list();
}

void ui_accounts_ask_remove(int slot, const char* name)
{
    s_remove_slot = slot;
    lv_label_set_text_fmt(s_remove_prompt, "Remove %s from this knob?", name);
    ui_screen_show(ui_Account_Remove_Screen);
}
