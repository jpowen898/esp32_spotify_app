idf_component_register(
  SRCS
    "ConsoleCommands.cpp"

  INCLUDE_DIRS
    "."

  REQUIRES
    "console"
    "esp_driver_usb_serial_jtag"
)
