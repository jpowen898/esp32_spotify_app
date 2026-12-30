# Gather all source files from the generated directories
file(GLOB UI_SRCS
    "generated/*.c"
    "generated/components/*.c"
    "generated/fonts/*.c"
    "generated/images/*.c"
    "generated/screens/*.c"
)

set(UI_INCLUDE_DIRS
    "."
    "generated/"
    "generated/components/"
    "generated/images/"
    "generated/screens/"
)

# SquareLine only exports a fonts directory when the project uses custom fonts
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/generated/fonts")
    list(APPEND UI_INCLUDE_DIRS "generated/fonts/")
endif()

idf_component_register(
    SRCS
        "display_init.cpp"
        "ui_accounts.c" "ui_battery.c" "ui_devices.c" "ui_img_shuffle.c" "ui_list.c"
        "ui_notice.c" "ui_now_playing.c"
        "ui_playlists.c" "ui_volume.c" "ui_wifi.c"
        ${UI_SRCS}
    REQUIRES
        lvgl
        lcd_touch_bsp
        esp_lcd_sh8601
        i2c_bsp
        lcd_bl_pwm_bsp
    INCLUDE_DIRS
        ${UI_INCLUDE_DIRS}
)
