/**
 * @file ui_notice.h
 * @brief Short message on LVGL's top layer, above every screen, closed with its x
 *
 * Tells the user that something they asked for did not happen. One notice shows at a time and a
 * new one replaces it. A tap on it closes it, and it closes by itself after a few seconds. Plain
 * LVGL; call with the LVGL lock held.
 */

#ifndef UI_NOTICE_H
#define UI_NOTICE_H

#ifdef __cplusplus
extern "C"
{
#endif

    /** Build the hidden notice. Call once, after ui_init(). */
    void ui_notice_init(void);

    /** Show a notice with this text, in place of any notice already showing. */
    void ui_notice_show(const char* text);

    void ui_notice_hide(void);

#ifdef __cplusplus
}
#endif

#endif // UI_NOTICE_H
