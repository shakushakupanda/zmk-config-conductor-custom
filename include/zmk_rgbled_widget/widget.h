/* ZMK フォークの Studio 処理が参照するヘッダー。実体は src/layer_color.c */
#pragma once

#include <stdint.h>

/* 色: 0=消灯 1=赤 2=緑 3=黄 4=青 5=紫 6=水色 7=白 */
uint8_t zmk_rgbled_widget_get_layer_color(uint8_t layer_index);
int zmk_rgbled_widget_set_layer_color(uint8_t layer_id, uint8_t color);
