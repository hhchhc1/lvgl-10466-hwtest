#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

/*
 * Board: WKS-ESP32-P4-CB
 * LCD  : 7" EK79007, 1024x600, MIPI DSI (2-lane), driven through the
 *        generic ili9881c vendor path.
 *
 * All values below are copied verbatim from
 *   hanma-p4-2.0/main/boards/wks-p4-cb/config.h  (MIPI_LCD_SCREEN == 7)
 * so the display behaves identically to the reference firmware.
 */

#include "esp_lcd_ili9881c.h"
#include "esp_lcd_mipi_dsi.h"
#include "driver/gpio.h"

/* ---------- Geometry ---------- */
#define DISPLAY_WIDTH   1024
#define DISPLAY_HEIGHT  600
#define DISPLAY_OFFSET_X  0
#define DISPLAY_OFFSET_Y  0
#define DISPLAY_SWAP_XY   false
#define DISPLAY_MIRROR_X  false
#define DISPLAY_MIRROR_Y  false

/* ---------- GPIOs ---------- */
#define PIN_NUM_LCD_RST         GPIO_NUM_22
#define DISPLAY_BACKLIGHT_PIN   GPIO_NUM_23
/* Pulled high on the reference board (panel power enable). */
#define BOARD_POWER_ENABLE_PIN  GPIO_NUM_12

/* ---------- MIPI DSI fixed parameters ---------- */
#define LCD_BIT_PER_PIXEL            (16)
#define LCD_MIPI_DSI_LANE_NUM        (2)
#define MIPI_DSI_PHY_PWR_LDO_CHAN    (3)
#define MIPI_DSI_PHY_PWR_LDO_VOLTAGE_MV (2500)
#define MIPI_DSI_LANE_BITRATE_MBPS   (700)

/* ---------- DPI timing (7" 1024x600) ---------- */
#define LCD_DPI_CLK_MHZ          50
#define LCD_H_SIZE               1024
#define LCD_V_SIZE               600
#define LCD_HSYNC_PULSE_WIDTH    20
#define LCD_HSYNC_BACK_PORCH     160
#define LCD_HSYNC_FRONT_PORCH    160
#define LCD_VSYNC_PULSE_WIDTH    10
#define LCD_VSYNC_BACK_PORCH     23
#define LCD_VSYNC_FRONT_PORCH    12

/* ---------- Panel init sequence (EK79007 via ili9881c) ---------- */
static const ili9881c_lcd_init_cmd_t lcd_init_cmds[] = {
    {0x80, (uint8_t[]){0x8B}, 1},
    {0x81, (uint8_t[]){0x78}, 1},
    {0x82, (uint8_t[]){0x84}, 1},
    {0x83, (uint8_t[]){0x88}, 1},
    {0x84, (uint8_t[]){0xA8}, 1},
    {0x85, (uint8_t[]){0xE3}, 1},
    {0x86, (uint8_t[]){0x88}, 1},
    {0xB1, (uint8_t[]){0x04}, 1},
    {0xB2, (uint8_t[]){0x10}, 1},
};
#define LCD_INIT_CMDS_SIZE  (sizeof(lcd_init_cmds) / sizeof(lcd_init_cmds[0]))

#endif /* _BOARD_CONFIG_H_ */
