if(CONFIG_BRIDGE_LUATOS_RECOVERY)
    set(bridge_sources "luatos_main.c" "d9w_recovery.c")
elseif(CONFIG_BRIDGE_LUATOS_UBOOT)
    set(bridge_sources "luatos_main.c" "uboot_probe.c"
        "uboot_io01_monitor.c" "uboot_io01_decode.c")
elseif(CONFIG_BRIDGE_LUATOS)
    set(bridge_sources "luatos_main.c" "luatos_frame.c")
else()
    set(bridge_sources "bridge_main.c" "bridge_control.c")
endif()

idf_component_register(
    SRCS ${bridge_sources}
    INCLUDE_DIRS "."
    REQUIRES esp_driver_gpio esp_driver_uart esp_driver_usb_serial_jtag esp_timer
    PRIV_REQUIRES esp_driver_rmt
)
