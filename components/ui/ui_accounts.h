/**
 * @file ui_accounts.h
 * @brief Hand-written Accounts UI: account list, QR code for linking, and removal prompt
 *
 * Adds an Accounts entry to the Settings screen that opens the list of linked Spotify accounts.
 * Tapping an account switches to it, holding it asks to remove it, and "Add account" shows a QR
 * code for a phone to scan. This module is pure LVGL: the application feeds it the accounts and
 * the link progress and receives the user's choices through callbacks. Call everything with the
 * LVGL lock held.
 */

#ifndef UI_ACCOUNTS_H
#define UI_ACCOUNTS_H

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        const char* name;
        int         slot;   ///< Handed back to the callbacks
        bool        active; ///< The account in use
    } ui_account_t;

    /// Called from LVGL event handlers, so they must not block or take the LVGL lock.
    typedef struct
    {
        void (*select)(int slot);
        void (*remove)(int slot);
        void (*link_start)(void); ///< The QR code screen was opened
        void (*link_stop)(void);  ///< The QR code screen was left
    } ui_accounts_callbacks_t;

    extern lv_obj_t* ui_Accounts_Screen;
    extern lv_obj_t* ui_Accounts_Container; ///< Scrolling column that holds the account rows
    extern lv_obj_t* ui_Account_Link_Screen;
    extern lv_obj_t* ui_Account_Remove_Screen;

    /** Build the Accounts UI. Call once after ui_init(). */
    void ui_accounts_init(const ui_accounts_callbacks_t* callbacks);

    /** Replace the account rows. */
    void ui_accounts_set_rows(const ui_account_t* accounts, int count);

    /** Show the link progress: url becomes the QR code (NULL hides it) above the message. */
    void ui_accounts_set_link(const char* url, const char* message);

    /** Go back to the account list if the QR code screen is showing. */
    void ui_accounts_link_finished(void);

    /** Ask whether to remove an account, as holding its row does. */
    void ui_accounts_ask_remove(int slot, const char* name);

#ifdef __cplusplus
}
#endif

#endif // UI_ACCOUNTS_H
