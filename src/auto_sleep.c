/*
 * SPDX-License-Identifier: MIT
 *
 * 一定時間操作がなければ左右の電源を切る(右手側のみ)。時間は conductor studio から変更できる。
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <zmk/activity.h>
#include <zmk/behavior.h>
#include <zmk/event_manager.h>
#include <zmk/events/activity_state_changed.h>
#include <zmk/studio/rpc.h>
#if IS_ENABLED(CONFIG_USB_DEVICE_STACK)
#include <zmk/usb.h>
#endif

LOG_MODULE_REGISTER(conductor_auto_sleep, CONFIG_ZMK_LOG_LEVEL);

#define MIN_MS (60 * 1000)
#define MAX_MS (4 * 60 * 60 * 1000)
#define RETRY_MS (60 * 1000)

static uint32_t timeout_ms = CONFIG_CONDUCTOR_SLEEP_DEFAULT_MS;

static void expired(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(sleep_work, expired);

static bool usb_powered(void) {
#if IS_ENABLED(CONFIG_USB_DEVICE_STACK)
    return zmk_usb_is_powered();
#else
    return false;
#endif
}

static void expired(struct k_work *work) {
    if (timeout_ms == 0 || zmk_activity_get_state() == ZMK_ACTIVITY_ACTIVE) {
        return;
    }
    if (usb_powered()) {
        k_work_schedule(&sleep_work, K_MSEC(RETRY_MS));
        return;
    }

    struct zmk_behavior_binding binding = {
        .behavior_dev = DEVICE_DT_NAME(DT_COMPAT_GET_ANY_STATUS_OKAY(conductor_behavior_power_off)),
    };
    struct zmk_behavior_binding_event event = {.timestamp = k_uptime_get()};

    zmk_behavior_invoke_binding(&binding, event, true);
}

/* 無操作が CONFIG_ZMK_IDLE_TIMEOUT 続くと IDLE になるので、残り時間だけ待つ */
static void restart(void) {
    if (timeout_ms == 0 || zmk_activity_get_state() == ZMK_ACTIVITY_ACTIVE) {
        k_work_cancel_delayable(&sleep_work);
    } else {
        k_work_reschedule(&sleep_work, K_MSEC(timeout_ms - CONFIG_ZMK_IDLE_TIMEOUT));
    }
}

BUILD_ASSERT(MIN_MS > CONFIG_ZMK_IDLE_TIMEOUT, "スリープの最短時間は IDLE までの時間より長くすること");

static uint32_t clamp_timeout(uint32_t ms) { return ms == 0 ? 0 : CLAMP(ms, MIN_MS, MAX_MS); }

static int on_activity(const zmk_event_t *eh) {
    if (zmk_activity_get_state() != ZMK_ACTIVITY_SLEEP) {
        restart();
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(conductor_auto_sleep, on_activity);
ZMK_SUBSCRIPTION(conductor_auto_sleep, zmk_activity_state_changed);

static int load(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg) {
    uint32_t ms;

    if (len != sizeof(ms)) {
        return -EINVAL;
    }
    int ret = read_cb(cb_arg, &ms, sizeof(ms));
    if (ret >= 0) {
        timeout_ms = clamp_timeout(ms);
        restart();
    }
    return ret < 0 ? ret : 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(conductor_sleep, "cdr_sleep", NULL, load, NULL, NULL);

static int reset(void) {
    timeout_ms = CONFIG_CONDUCTOR_SLEEP_DEFAULT_MS;
    restart();
    return settings_delete("cdr_sleep/ms");
}

ZMK_RPC_SUBSYSTEM_SETTINGS_RESET(conductor_sleep, reset);

static zmk_studio_Response get_sleep_timeout(const zmk_studio_Request *req) {
    zmk_pointing_GetSleepTimeoutResponse resp = {.timeout_ms = timeout_ms};

    return ZMK_RPC_RESPONSE(pointing, get_sleep_timeout, resp);
}

static zmk_studio_Response set_sleep_timeout(const zmk_studio_Request *req) {
    uint32_t ms =
        clamp_timeout(req->subsystem.pointing.request_type.set_sleep_timeout.timeout_ms);
    zmk_pointing_SetSleepTimeoutResponse resp = {
        .which_result = zmk_pointing_SetSleepTimeoutResponse_ok_tag, .result = {.ok = true}};

    if (settings_save_one("cdr_sleep/ms", &ms, sizeof(ms)) < 0) {
        resp.which_result = zmk_pointing_SetSleepTimeoutResponse_err_tag;
        resp.result.err = zmk_pointing_SetSensitivityErrorCode_SET_SENSITIVITY_ERR_STORAGE;
    } else {
        timeout_ms = ms;
        restart();
    }
    return ZMK_RPC_RESPONSE(pointing, set_sleep_timeout, resp);
}

ZMK_RPC_SUBSYSTEM_HANDLER(pointing, get_sleep_timeout, ZMK_STUDIO_RPC_HANDLER_SECURED);
ZMK_RPC_SUBSYSTEM_HANDLER(pointing, set_sleep_timeout, ZMK_STUDIO_RPC_HANDLER_SECURED);
