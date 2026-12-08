/*
 * lvgl_10466_hwtest — minimal ESP-IDF firmware that reproduces LVGL issue #10466
 * on real hardware (WKS-ESP32-P4-CB + 7" 1024x600 MIPI-DSI panel).
 *
 * Issue #10466: a 704x576 JPEG (RAW image descriptor backed by a memory buffer)
 * placed into a 180x110 lv_image with LV_IMAGE_ALIGN_COVER shows nothing.
 * The TJpgDec decoder only supports partial (MCU-row) decoding, and the SW
 * renderer refuses to transform partially decoded images:
 *   "Partially decoded images cannot be transformed"
 * An RGB565 image of the same size works, so it is decoder-specific.
 *
 * Build twice:
 *   1. revert_fix.ps1 + build -> stock LVGL master, bug visible (tile blank)
 *   2. apply_fix.ps1  + build -> full-decode path, JPEG scaled/cropped normally
 */

#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_ldo_regulator.h"

#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_mipi_dsi.h"

#include "esp_lvgl_port.h"
#include "lvgl.h"

#include "board_config.h"
#include "jpeg_test_image.h"

static const char *TAG = "lvgl_10466";

/* ------------------------------------------------------------------ */
/* Backlight: full on (the reference board drives it at 100% PWM).     */
/* ------------------------------------------------------------------ */
static void panel_power_init(void)
{
    /* Panel power enable, copied from the reference board constructor. */
    gpio_config_t pwr = {
        .pin_bit_mask = (1ULL << BOARD_POWER_ENABLE_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&pwr);
    gpio_set_level(BOARD_POWER_ENABLE_PIN, 1);
}

static void backlight_init(void)
{
    /*
     * The backlight boost converter on this panel needs a real switching (PWM)
     * signal: a steady DC high level (GPIO high, or LEDC at 100% duty) leaves it
     * off. 25 kHz at ~88% duty is visually steady and bright enough.
     */
    ledc_timer_config_t bl_timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 25000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&bl_timer));

    ledc_channel_config_t bl_channel = {
        .gpio_num = DISPLAY_BACKLIGHT_PIN,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 900, /* ~88% of 10-bit */
        .hpoint = 0,
        .flags = {
            .output_invert = 0,
        },
    };
    ESP_ERROR_CHECK(ledc_channel_config(&bl_channel));
    ESP_LOGI(TAG, "Backlight on: GPIO%d, 25kHz PWM duty=%d/1023",
             DISPLAY_BACKLIGHT_PIN, (int)ledc_get_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0));
}

/* ------------------------------------------------------------------ */
/* MIPI-DSI display bring-up (WKS-P4-CB, 7" EK79007 via ili9881c).     */
/* ------------------------------------------------------------------ */
static esp_lcd_panel_handle_t s_panel;
static esp_lcd_panel_io_handle_t s_panel_io;

static void mipi_display_init(void)
{
    /* LDO power for the MIPI DSI PHY. */
    ESP_LOGI(TAG, "Enable MIPI DSI PHY power (LDO ch%d, %dmV)",
             MIPI_DSI_PHY_PWR_LDO_CHAN, MIPI_DSI_PHY_PWR_LDO_VOLTAGE_MV);
    static esp_ldo_channel_handle_t phy_pwr_chan = NULL;
    esp_ldo_channel_config_t ldo_cfg = {
        .chan_id = MIPI_DSI_PHY_PWR_LDO_CHAN,
        .voltage_mv = MIPI_DSI_PHY_PWR_LDO_VOLTAGE_MV,
    };
    ESP_ERROR_CHECK(esp_ldo_acquire_channel(&ldo_cfg, &phy_pwr_chan));

    /* DSI bus. */
    esp_lcd_dsi_bus_handle_t mipi_dsi_bus = NULL;
    esp_lcd_dsi_bus_config_t bus_config = {
        .bus_id = 0,
        .num_data_lanes = LCD_MIPI_DSI_LANE_NUM,
        .phy_clk_src = MIPI_DSI_PHY_CLK_SRC_DEFAULT,
        .lane_bit_rate_mbps = MIPI_DSI_LANE_BITRATE_MBPS,
    };
    ESP_ERROR_CHECK(esp_lcd_new_dsi_bus(&bus_config, &mipi_dsi_bus));

    /* Panel IO (DBI). */
    esp_lcd_dbi_io_config_t dbi_config = {
        .virtual_channel = 0,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_dbi(mipi_dsi_bus, &dbi_config, &s_panel_io));

    /* DPI (video mode) timing. */
    esp_lcd_dpi_panel_config_t dpi_config = {
        .virtual_channel = 0,
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = LCD_DPI_CLK_MHZ,
        .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB565,
        .num_fbs = 1,
        .video_timing = {
            .h_size = LCD_H_SIZE,
            .v_size = LCD_V_SIZE,
            .hsync_pulse_width = LCD_HSYNC_PULSE_WIDTH,
            .hsync_back_porch = LCD_HSYNC_BACK_PORCH,
            .hsync_front_porch = LCD_HSYNC_FRONT_PORCH,
            .vsync_pulse_width = LCD_VSYNC_PULSE_WIDTH,
            .vsync_back_porch = LCD_VSYNC_BACK_PORCH,
            .vsync_front_porch = LCD_VSYNC_FRONT_PORCH,
        },
        .flags = {
            .use_dma2d = false,
        },
    };

    /*
     * Create the DPI panel directly instead of going through esp_lcd_new_panel_ili9881c().
     * The ILI9881C vendor driver unconditionally reads the panel ID over DCS
     * (esp_lcd_panel_io_rx_param of 0x00/0x01/0x02). The EK79007 controller used on
     * this 7" panel does not answer that read, and the DSI HAL polls the read FIFO
     * without a timeout, which hangs the CPU until the task watchdog fires.
     * Sending the documented init sequence by hand avoids that dead end.
     */
    ESP_LOGI(TAG, "Create MIPI DPI panel (EK79007, 7\" 1024x600)");
    ESP_ERROR_CHECK(esp_lcd_new_panel_dpi(mipi_dsi_bus, &dpi_config, &s_panel));

    /* Hardware reset: assert low, then release high and let the panel settle. */
    gpio_config_t rst_conf = {
        .pin_bit_mask = (1ULL << PIN_NUM_LCD_RST),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&rst_conf);
    gpio_set_level(PIN_NUM_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_NUM_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));

    /* Same command sequence the ILI9881C driver would send, minus the ID read. */
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_panel_io, 0xFF, (uint8_t[]){0x98, 0x81, 0x01}, 3));
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_panel_io, 0xB7, (uint8_t[]){0x03}, 1)); /* 2-lane */
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_panel_io, 0xFF, (uint8_t[]){0x98, 0x81, 0x00}, 3));
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_panel_io, 0x11, NULL, 0)); /* sleep out */
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_panel_io, 0x36, (uint8_t[]){0x00}, 1)); /* MADCTL: RGB */
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_panel_io, 0x3A, (uint8_t[]){0x55}, 1)); /* COLMOD: RGB565 */

    for(size_t i = 0; i < LCD_INIT_CMDS_SIZE; i++) {
        ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_panel_io, lcd_init_cmds[i].cmd,
                                                  lcd_init_cmds[i].data, lcd_init_cmds[i].data_bytes));
        if(lcd_init_cmds[i].delay_ms) {
            vTaskDelay(pdMS_TO_TICKS(lcd_init_cmds[i].delay_ms));
        }
    }

    /* Start the video stream, then switch the panel on. */
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_panel_io, 0x29, NULL, 0)); /* display on */
}

/* ------------------------------------------------------------------ */
/* LVGL on esp_lvgl_port (DSI path).                                  */
/* ------------------------------------------------------------------ */
static void lvgl_init(void)
{
    ESP_LOGI(TAG, "Initialize LVGL library");
    lv_init();

    ESP_LOGI(TAG, "Initialize LVGL port");
    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_priority = 4;
#if CONFIG_SOC_CPU_CORES_NUM > 1
    port_cfg.task_affinity = 1;
#endif
    lvgl_port_init(&port_cfg);

    ESP_LOGI(TAG, "Adding MIPI-DSI display %dx%d", DISPLAY_WIDTH, DISPLAY_HEIGHT);
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = s_panel_io,
        .panel_handle = s_panel,
        .control_handle = NULL,
        .buffer_size = (uint32_t)DISPLAY_WIDTH * DISPLAY_HEIGHT,
        .double_buffer = false,
        .hres = (uint32_t)DISPLAY_WIDTH,
        .vres = (uint32_t)DISPLAY_HEIGHT,
        .monochrome = false,
        .rotation = {
            .swap_xy = DISPLAY_SWAP_XY,
            .mirror_x = DISPLAY_MIRROR_X,
            .mirror_y = DISPLAY_MIRROR_Y,
        },
        .flags = {
            .buff_dma = false,
            .buff_spiram = true,
            .sw_rotate = true,
        },
    };
    const lvgl_port_display_dsi_cfg_t dsi_cfg = {
        .flags = {
            .avoid_tearing = false,
        },
    };
    lv_display_t *disp = lvgl_port_add_disp_dsi(&disp_cfg, &dsi_cfg);
    if (disp == NULL) {
        ESP_LOGE(TAG, "Failed to add display");
        return;
    }
    if (DISPLAY_OFFSET_X != 0 || DISPLAY_OFFSET_Y != 0) {
        lv_display_set_offset(disp, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y);
    }
}

/* ------------------------------------------------------------------ */
/* Test UI                                                            */
/* ------------------------------------------------------------------ */

/* A 180x110 tile that shows the 704x576 JPEG with the given inner align.
 * The dark background + white border make a blank tile unmistakable. */
static void make_jpeg_tile(lv_obj_t *parent, int32_t x, int32_t y,
                           lv_image_align_t align, const char *caption)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_obj_set_pos(img, x, y);
    lv_obj_set_size(img, 180, 110);
    lv_image_set_src(img, &jpeg_test_image);
    lv_obj_set_style_bg_color(img, lv_color_hex(0x202020), 0);
    lv_obj_set_style_bg_opa(img, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(img, 2, 0);
    lv_obj_set_style_border_color(img, lv_color_white(), 0);

    /* COVER / CONTAIN / STRETCH force a scaled draw -> hits the bug. */
    lv_image_set_inner_align(img, align);

    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, caption);
    lv_obj_set_pos(label, x, y + 114);
    lv_obj_set_width(label, 180);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
}

static lv_obj_t *make_label(lv_obj_t *parent, const char *text, int32_t x, int32_t y, int32_t w)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_width(label, w);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    return label;
}

static void create_test_ui(void)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_remove_style_all(screen);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x102040), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    make_label(screen,
               "LVGL issue #10466: 704x576 JPEG in a 180x110 lv_image (LV_IMAGE_ALIGN_COVER)",
               0, 8, DISPLAY_WIDTH);

    /* ---- Row 1: 180x110 tiles, one per inner align ---- */
    make_jpeg_tile(screen,  40,  44, LV_IMAGE_ALIGN_COVER,   "COVER (fill + crop)");
    make_jpeg_tile(screen, 280,  44, LV_IMAGE_ALIGN_CONTAIN, "CONTAIN (fit, letterbox)");
    make_jpeg_tile(screen, 520,  44, LV_IMAGE_ALIGN_STRETCH, "STRETCH (distort)");
    make_jpeg_tile(screen, 760,  44, LV_IMAGE_ALIGN_DEFAULT, "TOP-LEFT (no scaling)");

    /* ---- Row 2: exact 1:2 downscale, still a scaled draw ---- */
    make_label(screen, "352x288 = exact half size, still scaled (scale_x/scale_y != 256)",
               0, 200, DISPLAY_WIDTH);

    lv_obj_t *big = lv_image_create(screen);
    lv_obj_set_pos(big, 40, 226);
    lv_obj_set_size(big, 352, 288);
    lv_image_set_src(big, &jpeg_test_image);
    lv_obj_set_style_bg_color(big, lv_color_hex(0x202020), 0);
    lv_obj_set_style_bg_opa(big, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(big, 2, 0);
    lv_obj_set_style_border_color(big, lv_color_white(), 0);
    lv_image_set_inner_align(big, LV_IMAGE_ALIGN_COVER);

    lv_obj_t *info = lv_label_create(screen);
    lv_label_set_text(info,
                      "Before the fix: every scaled JPEG tile stays dark -\n"
                      "the decoder only delivers MCU rows, and the SW\n"
                      "renderer skips partially decoded images.\n\n"
                      "After the fix: all tiles show the scaled/cropped\n"
                      "photo; TOP-LEFT (unscaled) looks the same in both.");
    lv_obj_set_pos(info, 440, 240);
    lv_obj_set_width(info, 560);
    lv_obj_set_style_text_color(info, lv_color_white(), 0);

    make_label(screen,
               "Before fix: COVER / CONTAIN / STRETCH tiles are blank.  "
               "After fix: all tiles show the image.",
               0, 560, DISPLAY_WIDTH);
}

/* ------------------------------------------------------------------ */

void app_main(void)
{
    panel_power_init();
    mipi_display_init();
    lvgl_init();

    /* Lock the LVGL port while we build the UI from this task. */
    if (lvgl_port_lock(portMAX_DELAY)) {
        create_test_ui();
        lvgl_port_unlock();
    }

    /* Light up only after the first UI frame is ready: no init flicker. */
    backlight_init();

    ESP_LOGI(TAG, "UI ready. Display should stay lit now.");

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
