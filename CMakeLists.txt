# For more information about build system see
# https://docs.espressif.com/projects/esp-idf/en/latest/api-guides/build-system.html
# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.5)

# Workaround for GCC compiler crash on esp_lcd_panel_rgb.c
set(EXTRA_COMPONENT_DIRS "")

# 固件版本号（OTA 上报/比对用）—— 全工程唯一的版本来源。
# 代码里不要另写版本字符串，统一用 OTA_CurrentVersion() 读取。
set(PROJECT_VER "1.0.7")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(project-name)