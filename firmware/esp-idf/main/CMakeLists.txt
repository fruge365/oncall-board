# 应用组件：设备端主循环 + 板级 + 复用 firmware/src 的应用层
#
# 应用层（ui_layout / epd_frame / font / state_machine）在 ../../src，
# 这里只是把它们拉进 IDF 的编译单元，不放副本——一份代码两边用。

set(ONCALL_SRC "${CMAKE_CURRENT_LIST_DIR}/../../src")
set(ONCALL_INC "${CMAKE_CURRENT_LIST_DIR}/../../include")

idf_component_register(
    SRCS
        "app_main.c"
        "note4_board.c"
        "${ONCALL_SRC}/ui_layout.c"
        "${ONCALL_SRC}/ui_core.c"
        "${ONCALL_SRC}/state_machine.c"
        "${ONCALL_SRC}/epd_frame.c"
        "${ONCALL_SRC}/font.c"
    INCLUDE_DIRS
        "."
        "${ONCALL_SRC}"
        "${ONCALL_INC}"
    REQUIRES
        driver
        esp_driver_gpio
        esp_driver_i2c
)
