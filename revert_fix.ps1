# revert_fix.ps1 — restore the stock LVGL master sources (reproduces #10466)
#
# Set LVGL_DIR to point at your LVGL checkout if it is not at the default path.
$ErrorActionPreference = 'Stop'
$root   = Split-Path -Parent $MyInvocation.MyCommand.Path
$lvgl   = if ($env:LVGL_DIR) { $env:LVGL_DIR } else { Join-Path $root '..\..\lvgl-workspace\lv_port_pc_vscode\lvgl' }

$map = @{
    'lv_draw_image.c'            = 'src\draw\lv_draw_image.c'
    'lv_image_decoder_private.h' = 'src\image\lv_image_decoder_private.h'
    'lv_tjpgd.c'                 = 'src\image\lv_tjpgd.c'
}

foreach ($name in $map.Keys) {
    $target = Join-Path $lvgl $map[$name]
    if (-not (Test-Path $target)) { Write-Error "Target not found: $target (set LVGL_DIR)"; exit 1 }
    Copy-Item (Join-Path $root ("patch\{0}.orig" -f $name)) $target -Force
    (Get-Item $target).LastWriteTime = Get-Date
}

Write-Host "Reverted to stock LVGL master (bug present) at $lvgl" -ForegroundColor Yellow
Write-Host "Next: idf.py build flash monitor"
