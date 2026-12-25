/*
 * SPDX-License-Identifier: MIT
 *
 * 充電中:   黄色(赤+緑)で点灯
 * 低残量:   赤が5秒ごとに短く点滅
 * それ以外: 左手はいまのレイヤーの色、右手は消灯
 *
 * 充電の開始と停止は充電ICが自分で行う。ここでは状態を読むだけで、制御はしない。
 */
#include <zephyr/drivers/gpio.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <zmk/battery.h>
#include <zmk/event_manager.h>
#if IS_ENABLED(CONFIG_ZMK_SPLIT_PERIPHERAL_LAYER_STATE) && !IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
#define SHOW_LAYER 1
#include <zmk/events/split_layer_color_changed.h>
#include <zmk/events/split_layer_state_changed.h>
#else
#define SHOW_LAYER 0
#endif

#include "conductor.h"

LOG_MODULE_REGISTER(conductor_leds, CONFIG_ZMK_LOG_LEVEL);

#define POLL_MS 1000
#define BLINK_MS 50
#define BLINK_EVERY 5

static const struct gpio_dt_spec charging =
    GPIO_DT_SPEC_GET(DT_COMPAT_GET_ANY_STATUS_OKAY(conductor_charge_status), gpios);
static const struct gpio_dt_spec red = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec green = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec blue = GPIO_DT_SPEC_GET(DT_ALIAS(led2), gpios);

#define RED 1
#define YELLOW 3

static uint8_t layer_color;

/* ビット0=赤 1=緑 2=青 */
static void show(uint8_t color) {
    gpio_pin_set_dt(&red, color & 1);
    gpio_pin_set_dt(&green, (color >> 1) & 1);
    gpio_pin_set_dt(&blue, (color >> 2) & 1);
}

static void update(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(update_work, update);

static void update(struct k_work *work) {
    static uint8_t tick;
    static bool blinking;
    uint32_t next = POLL_MS;

    if (gpio_pin_get_dt(&charging) == 1) {
        blinking = false;
        show(YELLOW);
    } else if (blinking) {
        blinking = false;
        show(layer_color);
    } else {
        /* 0% は起動直後の未測定と区別できないので対象にしない */
        uint8_t soc = zmk_battery_state_of_charge();
        bool low = soc > 0 && soc <= CONFIG_CONDUCTOR_LOW_BATTERY_PERCENT;

        tick = (tick + 1) % BLINK_EVERY;
        blinking = low && tick == 0;
        show(blinking ? RED : layer_color);
        if (blinking) {
            next = BLINK_MS;
        }
    }
    k_work_schedule(&update_work, K_MSEC(next));
}

void conductor_leds_stop(void) {
    struct k_work_sync sync;

    k_work_cancel_delayable_sync(&update_work, &sync);
    show(0);
}

void conductor_leds_start(void) { k_work_reschedule(&update_work, K_NO_WAIT); }

#if SHOW_LAYER
static uint8_t layer_colors[32];

static int on_layer(const zmk_event_t *eh) {
    const struct zmk_split_layer_color_changed *c = as_zmk_split_layer_color_changed(eh);
    const struct zmk_split_layer_state_changed *s = as_zmk_split_layer_state_changed(eh);
    static uint8_t current;

    if (c && c->layer_id < ARRAY_SIZE(layer_colors)) {
        layer_colors[c->layer_id] = c->color_idx & 7;
    }
    if (s && s->layer < ARRAY_SIZE(layer_colors)) {
        current = s->layer;
    }
    layer_color = layer_colors[current];
    conductor_leds_start();
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(conductor_leds, on_layer);
ZMK_SUBSCRIPTION(conductor_leds, zmk_split_layer_color_changed);
ZMK_SUBSCRIPTION(conductor_leds, zmk_split_layer_state_changed);
#endif

static int leds_init(void) {
    const struct gpio_dt_spec *leds[] = {&red, &green, &blue};

    for (int i = 0; i < ARRAY_SIZE(leds); i++) {
        if (!gpio_is_ready_dt(leds[i]) || gpio_pin_configure_dt(leds[i], GPIO_OUTPUT_INACTIVE)) {
            LOG_ERR("LED %d を初期化できません", i);
            return -ENODEV;
        }
    }
    if (!gpio_is_ready_dt(&charging) || gpio_pin_configure_dt(&charging, GPIO_INPUT)) {
        LOG_ERR("充電状態ピンを初期化できません");
        return -ENODEV;
    }
    k_work_schedule(&update_work, K_MSEC(POLL_MS));
    return 0;
}

SYS_INIT(leds_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
