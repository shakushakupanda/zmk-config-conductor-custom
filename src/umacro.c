/*
 * SPDX-License-Identifier: MIT
 *
 * conductor studio から編集できるユーザーマクロ (&umacro N)。
 * 通信仕様は zmk-studio-messages の pointing.proto に従う。
 */
#define DT_DRV_COMPAT conductor_behavior_user_macro

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <drivers/behavior.h>
#include <dt-bindings/zmk/hid_usage_pages.h>
#include <zmk/behavior.h>
#include <zmk/events/keycode_state_changed.h>
#include <zmk/studio/rpc.h>

LOG_MODULE_REGISTER(conductor_umacro, CONFIG_ZMK_LOG_LEVEL);

#define SLOTS CONFIG_CONDUCTOR_MACRO_SLOTS
#define MAX_STEPS 64
#define NAME_SIZE 25
#define MAX_WAIT_MS 10000
#define MAX_TAP_MS 1000
#define MAX_HELD 8

struct step {
    uint8_t type;
    uint32_t value;
} __packed;

struct macro {
    char name[NAME_SIZE];
    uint16_t tap_ms;
    uint16_t wait_ms;
    uint8_t len;
    struct step steps[MAX_STEPS];
} __packed;

#define MACRO_SIZE(len) (offsetof(struct macro, steps) + (len) * sizeof(struct step))

/* 実行中のマクロ。途中で編集されても影響しないように写しを持つ */
struct runner {
    struct k_work_delayable work;
    struct macro m;
    uint32_t held[MAX_HELD];
    uint8_t held_len;
    uint8_t pos;
    bool tap_down;
    bool running;
    bool released;
    bool waiting_release;
};

static struct macro macros[SLOTS];
static struct runner runners[SLOTS];
static K_MUTEX_DEFINE(lock);

static void send_key(uint32_t key, bool pressed) {
    raise_zmk_keycode_state_changed_from_encoded(key, pressed, k_uptime_get());
}

static void hold(struct runner *r, uint32_t key) {
    if (r->held_len < MAX_HELD) {
        r->held[r->held_len++] = key;
        send_key(key, true);
    }
}

static void unhold(struct runner *r, uint32_t key) {
    for (int i = 0; i < r->held_len; i++) {
        if (r->held[i] == key) {
            r->held[i] = r->held[--r->held_len];
            send_key(key, false);
            return;
        }
    }
}

static void run(struct k_work *work) {
    struct k_work_delayable *dwork = k_work_delayable_from_work(work);
    struct runner *r = CONTAINER_OF(dwork, struct runner, work);

    while (r->pos < r->m.len) {
        const struct step *s = &r->m.steps[r->pos];
        uint32_t delay = 0;

        switch (s->type) {
        case zmk_pointing_MacroStepType_MACRO_STEP_TAP:
            if (!r->tap_down) {
                r->tap_down = true;
                send_key(s->value, true);
                k_work_schedule(&r->work, K_MSEC(r->m.tap_ms));
                return;
            }
            r->tap_down = false;
            send_key(s->value, false);
            delay = r->m.wait_ms;
            break;
        case zmk_pointing_MacroStepType_MACRO_STEP_PRESS:
            hold(r, s->value);
            delay = r->m.wait_ms;
            break;
        case zmk_pointing_MacroStepType_MACRO_STEP_RELEASE:
            unhold(r, s->value);
            delay = r->m.wait_ms;
            break;
        case zmk_pointing_MacroStepType_MACRO_STEP_WAIT:
            delay = s->value;
            break;
        case zmk_pointing_MacroStepType_MACRO_STEP_PAUSE_FOR_RELEASE:
            k_mutex_lock(&lock, K_FOREVER);
            r->waiting_release = !r->released;
            k_mutex_unlock(&lock);
            if (r->waiting_release) {
                return; /* キーを離したときに再開する */
            }
            break;
        default:
            break;
        }

        r->pos++;
        if (delay > 0) {
            k_work_schedule(&r->work, K_MSEC(delay));
            return;
        }
    }

    /* 離し忘れたキーが押されたまま残らないようにする */
    while (r->held_len > 0) {
        send_key(r->held[--r->held_len], false);
    }
    k_mutex_lock(&lock, K_FOREVER);
    r->running = false;
    k_mutex_unlock(&lock);
}

static int start(uint32_t slot, bool released) {
    if (slot >= SLOTS) {
        return -EINVAL;
    }

    struct runner *r = &runners[slot];

    k_mutex_lock(&lock, K_FOREVER);
    if (!r->running && macros[slot].len > 0) {
        r->m = macros[slot];
        r->pos = 0;
        r->tap_down = false;
        r->held_len = 0;
        r->released = released;
        r->waiting_release = false;
        r->running = true;
        k_work_schedule(&r->work, K_NO_WAIT);
    }
    k_mutex_unlock(&lock);
    return 0;
}

static int on_pressed(struct zmk_behavior_binding *binding, struct zmk_behavior_binding_event event) {
    start(binding->param1, false);
    return ZMK_BEHAVIOR_OPAQUE;
}

static int on_released(struct zmk_behavior_binding *binding,
                       struct zmk_behavior_binding_event event) {
    if (binding->param1 < SLOTS) {
        struct runner *r = &runners[binding->param1];

        k_mutex_lock(&lock, K_FOREVER);
        r->released = true;
        if (r->running && r->waiting_release) {
            r->waiting_release = false;
            k_work_schedule(&r->work, K_NO_WAIT);
        }
        k_mutex_unlock(&lock);
    }
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_parameter_value_metadata slot_values[] = {{
    .display_name = "Slot",
    .type = BEHAVIOR_PARAMETER_VALUE_TYPE_RANGE,
    .range = {.min = 0, .max = SLOTS - 1},
}};

static const struct behavior_parameter_metadata_set metadata_set[] = {{
    .param1_values = slot_values,
    .param1_values_len = ARRAY_SIZE(slot_values),
}};

static const struct behavior_parameter_metadata metadata = {
    .sets_len = ARRAY_SIZE(metadata_set),
    .sets = metadata_set,
};

static const struct behavior_driver_api api = {
    .binding_pressed = on_pressed,
    .binding_released = on_released,
    .parameter_metadata = &metadata,
};

static int umacro_init(const struct device *dev) {
    for (int i = 0; i < SLOTS; i++) {
        k_work_init_delayable(&runners[i].work, run);
    }
    return 0;
}

BEHAVIOR_DT_INST_DEFINE(0, umacro_init, NULL, NULL, NULL, POST_KERNEL,
                        CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &api);

/* ---- 保存 ---- */

static int load(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg) {
    char *end;
    unsigned long slot = strtoul(name, &end, 10);
    struct macro m = {0};

    if (end == name || slot >= SLOTS) {
        return -ENOENT;
    }
    if (len < MACRO_SIZE(0) || len > sizeof(m)) {
        return -EINVAL;
    }

    int ret = read_cb(cb_arg, &m, len);
    if (ret < 0) {
        return ret;
    }
    if (m.len > MAX_STEPS || len != MACRO_SIZE(m.len)) {
        return -EINVAL;
    }
    m.name[NAME_SIZE - 1] = 0;
    k_mutex_lock(&lock, K_FOREVER);
    macros[slot] = m;
    k_mutex_unlock(&lock);
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(conductor_umacro, "cdr_macro", NULL, load, NULL, NULL);

static int save(uint32_t slot, const struct macro *m) {
    char key[20];

    snprintf(key, sizeof(key), "cdr_macro/%u", (unsigned)slot);
    return m->len ? settings_save_one(key, m, MACRO_SIZE(m->len)) : settings_delete(key);
}

static int reset_all(void) {
    static const struct macro empty;

    for (int i = 0; i < SLOTS; i++) {
        k_mutex_lock(&lock, K_FOREVER);
        macros[i] = empty;
        k_mutex_unlock(&lock);
        save(i, &empty);
    }
    return 0;
}

ZMK_RPC_SUBSYSTEM_SETTINGS_RESET(conductor_umacro, reset_all);

/* ---- Studio との通信 ---- */

static zmk_studio_Response get_macro_info(const zmk_studio_Request *req) {
    zmk_pointing_GetMacroInfoResponse resp = {
        .slot_count = SLOTS,
        .max_steps = MAX_STEPS,
        .max_name_bytes = NAME_SIZE - 1,
        .max_wait_ms = MAX_WAIT_MS,
        .max_tap_ms = MAX_TAP_MS,
    };
    return ZMK_RPC_RESPONSE(pointing, get_macro_info, resp);
}

static zmk_studio_Response get_macro(const zmk_studio_Request *req) {
    uint32_t slot = req->subsystem.pointing.request_type.get_macro.slot;
    zmk_pointing_GetMacroResponse resp = zmk_pointing_GetMacroResponse_init_zero;

    if (slot >= SLOTS) {
        resp.which_result = zmk_pointing_GetMacroResponse_err_tag;
        resp.result.err = zmk_pointing_MacroErrorCode_MACRO_ERR_INVALID_SLOT;
        return ZMK_RPC_RESPONSE(pointing, get_macro, resp);
    }

    resp.which_result = zmk_pointing_GetMacroResponse_macro_tag;
    k_mutex_lock(&lock, K_FOREVER);
    const struct macro *m = &macros[slot];
    strncpy(resp.result.macro.name, m->name, sizeof(resp.result.macro.name) - 1);
    resp.result.macro.tap_ms = m->tap_ms;
    resp.result.macro.wait_ms = m->wait_ms;
    resp.result.macro.steps_count = m->len;
    for (int i = 0; i < m->len; i++) {
        resp.result.macro.steps[i].type = m->steps[i].type;
        resp.result.macro.steps[i].value = m->steps[i].value;
    }
    k_mutex_unlock(&lock);
    return ZMK_RPC_RESPONSE(pointing, get_macro, resp);
}

static bool step_valid(const zmk_pointing_MacroStep *s) {
    uint32_t page = (s->value >> 16) & 0xFF;

    switch (s->type) {
    case zmk_pointing_MacroStepType_MACRO_STEP_TAP:
    case zmk_pointing_MacroStepType_MACRO_STEP_PRESS:
    case zmk_pointing_MacroStepType_MACRO_STEP_RELEASE:
        return (page == HID_USAGE_KEY || page == HID_USAGE_CONSUMER) && (s->value & 0xFFFF) != 0;
    case zmk_pointing_MacroStepType_MACRO_STEP_WAIT:
        return s->value <= MAX_WAIT_MS;
    case zmk_pointing_MacroStepType_MACRO_STEP_PAUSE_FOR_RELEASE:
        return true;
    default:
        return false;
    }
}

static zmk_studio_Response macro_set_error(zmk_pointing_MacroErrorCode err) {
    zmk_pointing_SetMacroResponse resp = {.which_result = zmk_pointing_SetMacroResponse_err_tag,
                                          .result = {.err = err}};
    return ZMK_RPC_RESPONSE(pointing, set_macro, resp);
}

static zmk_studio_Response set_macro(const zmk_studio_Request *req) {
    const zmk_pointing_SetMacroRequest *set = &req->subsystem.pointing.request_type.set_macro;
    const zmk_pointing_Macro *in = &set->macro;
    static struct macro m; /* RPC は1スレッドで順に処理される */

    if (set->slot >= SLOTS) {
        return macro_set_error(zmk_pointing_MacroErrorCode_MACRO_ERR_INVALID_SLOT);
    }
    if (in->steps_count > MAX_STEPS || in->tap_ms > MAX_TAP_MS || in->wait_ms > MAX_WAIT_MS) {
        return macro_set_error(zmk_pointing_MacroErrorCode_MACRO_ERR_INVALID);
    }

    memset(&m, 0, sizeof(m));
    if (in->steps_count > 0) {
        strncpy(m.name, in->name, NAME_SIZE - 1);
        m.tap_ms = in->tap_ms;
        m.wait_ms = in->wait_ms;
        m.len = in->steps_count;
    }
    for (int i = 0; i < in->steps_count; i++) {
        if (!step_valid(&in->steps[i])) {
            return macro_set_error(zmk_pointing_MacroErrorCode_MACRO_ERR_INVALID);
        }
        m.steps[i].type = in->steps[i].type;
        m.steps[i].value = in->steps[i].value;
    }

    if (save(set->slot, &m) < 0) {
        return macro_set_error(zmk_pointing_MacroErrorCode_MACRO_ERR_STORAGE);
    }
    k_mutex_lock(&lock, K_FOREVER);
    macros[set->slot] = m;
    k_mutex_unlock(&lock);

    zmk_pointing_SetMacroResponse resp = {.which_result = zmk_pointing_SetMacroResponse_ok_tag,
                                          .result = {.ok = true}};
    return ZMK_RPC_RESPONSE(pointing, set_macro, resp);
}

static zmk_studio_Response run_macro(const zmk_studio_Request *req) {
    zmk_pointing_RunMacroResponse resp = {.which_result = zmk_pointing_RunMacroResponse_ok_tag,
                                          .result = {.ok = true}};

    if (start(req->subsystem.pointing.request_type.run_macro.slot, true) < 0) {
        resp.which_result = zmk_pointing_RunMacroResponse_err_tag;
        resp.result.err = zmk_pointing_MacroErrorCode_MACRO_ERR_INVALID_SLOT;
    }
    return ZMK_RPC_RESPONSE(pointing, run_macro, resp);
}

ZMK_RPC_SUBSYSTEM_HANDLER(pointing, get_macro_info, ZMK_STUDIO_RPC_HANDLER_SECURED);
ZMK_RPC_SUBSYSTEM_HANDLER(pointing, get_macro, ZMK_STUDIO_RPC_HANDLER_SECURED);
ZMK_RPC_SUBSYSTEM_HANDLER(pointing, set_macro, ZMK_STUDIO_RPC_HANDLER_SECURED);
ZMK_RPC_SUBSYSTEM_HANDLER(pointing, run_macro, ZMK_STUDIO_RPC_HANDLER_SECURED);
