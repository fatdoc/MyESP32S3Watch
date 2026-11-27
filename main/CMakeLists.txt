# GUI Guider 导出的界面代码（generated + custom，含字体/图片），移植自 sim/guider_ui
file(GLOB_RECURSE GUIDER_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/guider_ui/generated/*.c"
    "${CMAKE_CURRENT_LIST_DIR}/guider_ui/custom/*.c"
)

idf_component_register(SRCS "main.c"
                            "Src/hw_i2c.c"
                            "Src/lcd_init.c"
                            "Src/lcd.c"
                            "Src/cst816.c"
                            "Src/lcd_demo.c"
                            "Src/lv_port.c"
                            "Src/lv_ui_guider.c"
                            "Src/lv_font_zi24_loading.c"
                            "Src/lv_font_zi16_ui.c"
                            "Src/lv_font_zi22_autooff.c"
                            "Src/lv_font_zi16_report.c"
                            "Src/lv_font_zi20_msg.c"
                            "Src/lv_font_zi22_sed.c"
                            "Src/lv_font_zi18_sed.c"
                            "Src/lv_font_zi18_ota.c"
                            "Src/lv_font_zi24_ota.c"
                            "Src/lv_font_zi16_tv.c"
                            "Src/lv_font_zi20_tv.c"
                            "Src/lv_font_zi24_alarm.c"
                            "Src/lv_font_zi24_fall.c"
                            "Src/lv_font_zi18_sleep.c"
                            "Src/button.c"
                            "Src/max30102.c"
                            "Src/aht20.c"
                            "Src/mpu6050.c"
                            "Src/health.c"
                            "Src/ui.c"
                            "Src/buzzer.c"
                            "Src/music.c"
                            "Src/fall_detect.c"
                            "Src/weather.c"
                            "Src/weather_icons.c"
                            "Src/msg_image.c"
                            "Src/battery.c"
                            "Src/iot_cloud.c"
                            "Src/ota_update.c"
                            "Src/wallpaper.c"
                            "Src/web_up.c"
                            "Src/tv_video.c"
                            "Src/rtc_rx8130.c"
                            "Src/power_mode.c"
                            "Src/sleep_stage.c"
                            ${GUIDER_SOURCES}
                    INCLUDE_DIRS "." "Inc/." "guider_ui/generated" "guider_ui/custom"
                             "lib/esp_new_jpeg/include"
                    REQUIRES lvgl
                             driver
                             esp_driver_gpio
                             esp_driver_spi
                             esp_driver_i2c
                             esp_driver_ledc
                             nvs_flash
                             esp_wifi
                             esp_event
                             esp_netif
                             mqtt
                             mbedtls
                             json
                             spiffs
                             esp_timer
                             esp_pm
                             esp_adc
                             esp_http_client
                             esp_http_server
                             esp_https_ota
                             app_update)

# 小电视 MJPEG 解码库（乐鑫官方预编译版，自包含，只依赖 esp_log/heap/libc）
target_link_libraries(${COMPONENT_LIB} PRIVATE
                      "${CMAKE_CURRENT_LIST_DIR}/lib/esp_new_jpeg/libesp_new_jpeg.a")

target_compile_definitions(${COMPONENT_LIB} PUBLIC LV_CONF_INCLUDE_SIMPLE)

# 小电视视频：构建时把 main/assets 打成 SPIFFS 镜像，idf.py flash 一并烧进 storage 分区
# （tv1.bin 运行时位于 /spiffs/tv1.bin，由 tv_video.c 加载进 PSRAM 播放）
spiffs_create_partition_image(storage assets FLASH_IN_PROJECT)
