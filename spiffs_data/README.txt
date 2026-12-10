将 LVGL 二进制中文字库 gb2312_16.bin 放置在本目录（spiffs_data/）后执行 idf.py build，
构建系统会自动将其打包进 ESP32-S3 的 storage (SPIFFS) 分区，实现不插 TF 卡也能显示完整中文。
若同时插入 TF 卡并在 /sdcard/fonts/gb2312_16.bin 放置了自定义字库，开机将优先加载 TF 卡字库。
