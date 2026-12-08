# LVGL issue #10466 — hardware test

Minimal ESP-IDF project that reproduces [lvgl/lvgl#10466](https://github.com/lvgl/lvgl/issues/10466)
on real hardware.

A 704x576 JPEG stored in a memory buffer (`lv_image_dsc_t`, `cf = RAW`) shown in
a 180x110 `lv_image` with `LV_IMAGE_ALIGN_COVER` renders nothing. The TJpgDec
decoder only implements `decoder_get_area()` (one MCU row at a time) and never
sets `dsc->decoded`, so `img_decode_and_draw()` in `lv_draw_image.c` bails out:

```
Partially decoded images cannot be transformed
```

`COVER`, `CONTAIN` and `STRETCH` all need a scale, so the whole image is skipped.
An RGB565 image of the same size has a full decoded buffer and works.

## Hardware

- ESP32-P4 (chip rev v1.3), 16 MB flash, 32 MB PSRAM @ 200 MHz
- 7" MIPI-DSI panel, 1024x600, EK79007 controller

## Demo

Five tiles use the same 704x576 JPEG (a red/green/blue/yellow quadrant image,
embedded as a C array in `main/jpeg_test_image.c`):

- four 180x110 tiles with `COVER`, `CONTAIN`, `STRETCH`, `TOP-LEFT`
- one 352x288 tile (`COVER`, exactly 1:2 downscale — still a transform)

Before the fix, every scaled tile stays dark; only `TOP-LEFT` (no scaling) shows
the image. After the fix, all tiles render the scaled/cropped image.

**Before** — `COVER` / `CONTAIN` / `STRETCH` and the 352x288 tile are blank:

![before](media/before-landscape.jpg)

**After** — all tiles show the image:

![after](media/after-landscape.jpg)

Serial log, before: 4x `Partially decoded images cannot be transformed`.
After: no such warning.

## Build

Built with ESP-IDF v5.5.1, LVGL master as a component.

1. LVGL is taken from a local master checkout through `override_path` in
   `main/idf_component.yml` (default `../../lvgl-workspace/lv_port_pc_vscode/lvgl`).
   Point it at your LVGL checkout, or set `LVGL_DIR` for the patch scripts.
2. `sdkconfig.defaults` enables what the test needs: `LV_USE_TJPGD`,
   `LV_USE_FS_MEMFS` (master decodes in-memory JPEGs through the FS layer), and
   `LV_USE_CLIB_MALLOC` + `CONFIG_SPIRAM_USE_MALLOC` because the fix temporarily
   allocates a whole RGB888 frame (704 * 576 * 3 = 1.19 MB).
3. Reproduce / fix:

```
.\revert_fix.ps1   # stock LVGL master  -> bug is visible
idf.py build flash

.\apply_fix.ps1    # 3-file fix        -> bug is gone
idf.py build flash
```

The files under `patch/` are the same change as
[lvgl/lvgl#11164](https://github.com/lvgl/lvgl/pull/11164), based on master
`e271c71e3`.

## Links

- Issue: https://github.com/lvgl/lvgl/issues/10466
- PR: https://github.com/lvgl/lvgl/pull/11164
