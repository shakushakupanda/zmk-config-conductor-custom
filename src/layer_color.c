/*
 * SPDX-License-Identifier: MIT
 *
 * レイヤーごとのLED色(右手側)。色を保存し、いまのレイヤーの色を左手に送る。
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <zmk/event_manager.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/keymap.h>
#include <zmk/split/central.h>
#include <zmk/studio/rpc.h>
#include <zmk_rgbled_widget/widget.h>

LOG_MODULE_REGISTER(conductor_layer_color, CONFIG_ZMK_LOG_LEVEL);

#define COLORS 8

/* 1-6 は公式の初期色と同じ。7-11 は接続先別で常に有効になりうるので、電池のため消灯 */
static const uint8_t defaults[] = {0, 4, 2, 3, 5, 5, 1, 0, 0, 0, 0, 0, 7, 6};
BUILD_ASSERT(ARRAY_SIZE(defaults) == ZMK_KEYMAP_LAYERS_LEN, "レイヤー数と色の数を合わせること");

static uint8_t colors[ZMK_KEYMAP_LAYERS_LEN] = {0, 4, 2, 3, 5, 5, 1, 0, 0, 0, 0, 0, 7, 6};

static void send(struct k_work *work) {
    uint8_t id = zmk_keymap_layer_index_to_id(zmk_keymap_highest_layer_active());

    if (id >= ARRAY_SIZE(colors)) {
        return;
    }
    /* 色を毎回添えるので、左手は再接続しても正しい色になる */
    zmk_split_central_update_layer_color(id, colors[id]);
    zmk_split_central_update_layer(id);
}

static K_WORK_DELAYABLE_DEFINE(send_work, send);

static void save(struct k_work *work) { settings_save_one("cdr_color/v", colors, sizeof(colors)); }

static K_WORK_DELAYABLE_DEFINE(save_work, save);

uint8_t zmk_rgbled_widget_get_layer_color(uint8_t layer_index) {
    uint8_t id = zmk_keymap_layer_index_to_id(layer_index);

    return id < ARRAY_SIZE(colors) ? colors[id] : 0;
}

int zmk_rgbled_widget_set_layer_color(uint8_t layer_id, uint8_t color) {
    if (layer_id >= ARRAY_SIZE(colors) || color >= COLORS) {
        return -EINVAL;
    }
    colors[layer_id] = color;
    k_work_reschedule(&save_work, K_SECONDS(2));
    k_work_reschedule(&send_work, K_NO_WAIT);
    return 0;
}

static int on_event(const zmk_event_t *eh) {
    /* 左手の電池通知は接続直後にも届くので、再接続時の送り直しに使う */
    k_work_reschedule(&send_work, K_MSEC(10));
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(conductor_layer_color, on_event);
ZMK_SUBSCRIPTION(conductor_layer_color, zmk_layer_state_changed);
ZMK_SUBSCRIPTION(conductor_layer_color, zmk_peripheral_battery_state_changed);

static int load(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg) {
    uint8_t saved[ARRAY_SIZE(colors)];

    if (len != sizeof(saved)) {
        return -EINVAL;
    }
    int ret = read_cb(cb_arg, saved, sizeof(saved));
    if (ret < 0) {
        return ret;
    }
    for (int i = 0; i < ARRAY_SIZE(colors); i++) {
        colors[i] = saved[i] < COLORS ? saved[i] : 0;
    }
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(conductor_color, "cdr_color", NULL, load, NULL, NULL);

static int reset(void) {
    memcpy(colors, defaults, sizeof(colors));
    k_work_cancel_delayable(&save_work);
    k_work_reschedule(&send_work, K_NO_WAIT);
    return settings_delete("cdr_color/v");
}

ZMK_RPC_SUBSYSTEM_SETTINGS_RESET(conductor_color, reset);
