/*
 * SPDX-License-Identifier: MIT
 *
 * この半分の電源を切るビヘイビア。右手が GLOBAL で呼ぶと左右とも切れる。
 * ZMK のディープスリープと同じ手順なので、キーを押すと起動する。
 */
#define DT_DRV_COMPAT conductor_behavior_power_off

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/poweroff.h>

#include <drivers/behavior.h>
#include <zmk/activity.h>
#include <zmk/behavior.h>
#include <zmk/pm.h>
#if IS_ENABLED(CONFIG_USB_DEVICE_STACK)
#include <zmk/usb.h>
#endif

#include "conductor.h"

LOG_MODULE_REGISTER(conductor_power_off, CONFIG_ZMK_LOG_LEVEL);

static void power_off(struct k_work *work) {
#if IS_ENABLED(CONFIG_USB_DEVICE_STACK)
    if (zmk_usb_is_powered()) {
        return;
    }
#endif
    /* 電源を切っても GPIO の出力は残るので、先に消灯する */
    conductor_leds_stop();

    /* トラックボールは SLEEP を受けて常時動作をやめる。SPI を止める前に知らせる */
    zmk_activity_set_state(ZMK_ACTIVITY_SLEEP);

    if (zmk_pm_suspend_devices() < 0) {
        LOG_ERR("停止できないデバイスがあるため、電源を切りません");
        zmk_pm_resume_devices();
        zmk_activity_set_state(ZMK_ACTIVITY_ACTIVE);
        conductor_leds_start();
        return;
    }
    sys_poweroff();
}

static K_WORK_DELAYABLE_DEFINE(power_off_work, power_off);

static int on_pressed(struct zmk_behavior_binding *binding, struct zmk_behavior_binding_event event) {
    /* 左手への指示が無線で届くまで待つ */
    k_work_schedule(&power_off_work, K_MSEC(500));
    return ZMK_BEHAVIOR_OPAQUE;
}

static int on_released(struct zmk_behavior_binding *binding,
                       struct zmk_behavior_binding_event event) {
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api api = {
    .binding_pressed = on_pressed,
    .binding_released = on_released,
    .locality = BEHAVIOR_LOCALITY_GLOBAL,
};

BEHAVIOR_DT_INST_DEFINE(0, NULL, NULL, NULL, NULL, POST_KERNEL,
                        CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &api);
