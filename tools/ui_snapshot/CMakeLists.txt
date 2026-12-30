# Host build that renders the knob's LVGL screens to image files. Run it via tools/ui_snapshot.sh.
cmake_minimum_required(VERSION 3.16)
project(ui_snapshot C)

set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(LVGL ${ROOT}/managed_components/lvgl__lvgl)

file(GLOB_RECURSE LVGL_SRCS ${LVGL}/src/*.c)
file(GLOB_RECURSE UI_SRCS ${ROOT}/components/ui/generated/*.c)

file(GLOB HAND_WRITTEN_SRCS ${ROOT}/components/ui/ui_*.c)

add_executable(ui_snapshot main.c ${HAND_WRITTEN_SRCS} ${UI_SRCS} ${LVGL_SRCS})
target_include_directories(ui_snapshot PRIVATE
    ${LVGL}
    ${ROOT}/components/ui
    ${ROOT}/components/ui/generated
    ${ROOT}/build/config # sdkconfig.h, so the render uses the firmware's LVGL configuration
)
target_compile_definitions(ui_snapshot PRIVATE
    LV_CONF_KCONFIG_EXTERNAL_INCLUDE=<sdkconfig.h>
    IRAM_ATTR=
)
target_link_libraries(ui_snapshot m)
