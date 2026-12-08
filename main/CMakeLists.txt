idf_component_register(
    SRCS "main.c" "jpeg_test_image.c"
    INCLUDE_DIRS "."
    REQUIRES
        esp_lcd
        esp_lvgl_port
        lvgl
        driver
        esp_timer
        esp_lcd_ili9881c
)
