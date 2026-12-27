idf_component_register(
    SRCS "main.c" "ui.c" "wallpaper_homeview.c" "screen_shot.c" "bridge_rx.c" "pmu.cpp" "wifi.c" "udp_rx.c" "qmi.cpp" "ble_hid.c" "bemfa.c"
         "fonts/cn_16.c" "fonts/cn_24.c" "fonts/gb2312_16.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_usb_serial_jtag json XPowersLib esp_wifi esp_netif nvs_flash lwip
             esp_driver_i2c bt esp_hid mqtt mbedtls spiffs esp_http_server)

# 将 ../spiffs_data 打包到 storage (SPIFFS) 分区；把 gb2312_16.bin 放入 spiffs_data/ 即可内置中文字库
spiffs_create_partition_image(storage ../spiffs_data FLASH_IN_PROJECT)
