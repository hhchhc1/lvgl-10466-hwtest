cmake_minimum_required(VERSION 3.16)

# Set target before including project.cmake so the first build does not ask.
set(IDF_TARGET esp32p4)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(lvgl_10466_hwtest)
