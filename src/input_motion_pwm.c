/*
 * Copyright (c) 2026 The module-tester contributors
 *
 * SPDX-License-Identifier: MIT
 */

#define DT_DRV_COMPAT zmk_input_motion_pwm

#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <zmk/input_motion_pwm.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#define BRT_MAX 100

struct input_motion_pwm_config {
    struct pwm_dt_spec pwm;
    const uint16_t *input_codes;
    size_t input_codes_len;
    uint32_t bucket_capacity;
    uint32_t motion_bucket_fill_scale;
    uint32_t motion_bucket_fill_min;
    uint32_t motion_bucket_fill_max;
    uint32_t bucket_leak_interval_ms;
    uint32_t bucket_leak_per_interval;
    uint32_t bucket_leak_extra_at_full;
    uint32_t force_smoothing;
};

struct input_motion_pwm_data {
    struct k_work_delayable leak_work;
    uint8_t force;
    uint32_t bucket_level;
};

struct input_motion_pwm_state {
    uint8_t brightness;
    bool on;
};

static struct input_motion_pwm_state state = {.brightness = DT_INST_PROP(0, force),
                                              .on = (DT_INST_PROP(0, force) > 0)};

static int input_motion_pwm_set(const struct device *dev, uint8_t force) {
    const struct input_motion_pwm_config *config = dev->config;
    force = MIN(force, BRT_MAX);
    uint32_t pulse = ((uint64_t)config->pwm.period * force) / BRT_MAX;

    return pwm_set_pulse_dt(&config->pwm, pulse);
}

static bool input_motion_pwm_code_matches(const struct input_motion_pwm_config *config,
                                          uint16_t code) {
    for (size_t i = 0; i < config->input_codes_len; i++) {
        if (config->input_codes[i] == code) {
            return true;
        }
    }

    return false;
}

static uint8_t input_motion_pwm_calc_bucket_force(const struct input_motion_pwm_config *config,
                                                  uint32_t bucket_level) {
    uint8_t brightness = zmk_input_motion_pwm_get_brt();

    if (brightness == 0 || bucket_level == 0 || config->bucket_capacity == 0) {
        return 0;
    }

    bucket_level = MIN(bucket_level, config->bucket_capacity);
    return ((uint32_t)brightness * bucket_level) / config->bucket_capacity;
}

static uint8_t input_motion_pwm_smooth_force(const struct input_motion_pwm_config *config,
                                             const struct input_motion_pwm_data *data,
                                             uint8_t force) {
    if (force == 0 || config->force_smoothing == 0 || data->force == 0) {
        return force;
    }

    uint32_t weight = config->force_smoothing;
    return (((uint32_t)data->force * weight) + force) / (weight + 1);
}

static int input_motion_pwm_apply_bucket(const struct device *dev) {
    const struct input_motion_pwm_config *config = dev->config;
    struct input_motion_pwm_data *data = dev->data;
    uint8_t force = input_motion_pwm_calc_bucket_force(config, data->bucket_level);

    force = input_motion_pwm_smooth_force(config, data, force);
    int err = input_motion_pwm_set(dev, force);
    if (err < 0) {
        LOG_WRN("Failed to set motion PWM: %d", err);
        return err;
    }

    data->force = force;
    return 0;
}

static uint32_t input_motion_pwm_calc_fill(const struct input_motion_pwm_config *config,
                                           int32_t value) {
    if (config->motion_bucket_fill_scale == 0) {
        return 0;
    }

    uint32_t magnitude = value < 0 ? (uint32_t)(-(int64_t)value) : (uint32_t)value;
    uint32_t fill = MIN((uint64_t)magnitude * config->motion_bucket_fill_scale, UINT32_MAX);
    uint32_t min_fill = MIN(config->motion_bucket_fill_min, config->motion_bucket_fill_max);

    return CLAMP(fill, min_fill, config->motion_bucket_fill_max);
}

static uint32_t input_motion_pwm_calc_leak(const struct input_motion_pwm_config *config,
                                           uint32_t bucket_level) {
    if (config->bucket_leak_extra_at_full == 0 || bucket_level == 0) {
        return config->bucket_leak_per_interval;
    }

    bucket_level = MIN(bucket_level, config->bucket_capacity);
    uint32_t extra_leak = ((uint64_t)config->bucket_leak_extra_at_full * bucket_level) /
                          config->bucket_capacity;

    return config->bucket_leak_per_interval + extra_leak;
}

static void input_motion_pwm_leak(const struct device *dev) {
    const struct input_motion_pwm_config *config = dev->config;
    struct input_motion_pwm_data *data = dev->data;
    uint32_t leak = input_motion_pwm_calc_leak(config, data->bucket_level);

    data->bucket_level = data->bucket_level > leak ? data->bucket_level - leak : 0;
    if (input_motion_pwm_apply_bucket(dev) < 0) {
        return;
    }

    if (data->bucket_level > 0) {
        k_work_reschedule(&data->leak_work, K_MSEC(config->bucket_leak_interval_ms));
    }
}

#define INPUT_MOTION_PWM_OFF_INST(n)                                                              \
    do {                                                                                           \
        const struct device *dev = DEVICE_DT_INST_GET(n);                                          \
        struct input_motion_pwm_data *data = dev->data;                                            \
        k_work_cancel_delayable(&data->leak_work);                                                 \
        data->bucket_level = 0;                                                                    \
        data->force = 0;                                                                           \
        int err = input_motion_pwm_set(dev, 0);                                                    \
        if (err < 0) {                                                                             \
            LOG_WRN("Failed to turn off motion PWM: %d", err);                                   \
        }                                                                                          \
    } while (false);

static int input_motion_pwm_off_all(void) {
    DT_INST_FOREACH_STATUS_OKAY(INPUT_MOTION_PWM_OFF_INST)
    return 0;
}

#if IS_ENABLED(CONFIG_SETTINGS)
static void input_motion_pwm_save_work_handler(struct k_work *work) {
    settings_save_one("input_motion_pwm/state", &state, sizeof(state));
}

static struct k_work_delayable input_motion_pwm_save_work;

static void input_motion_pwm_settings_init(void) {
    static bool initialized;

    if (initialized) {
        return;
    }

    k_work_init_delayable(&input_motion_pwm_save_work, input_motion_pwm_save_work_handler);
    initialized = true;
}
#else
static void input_motion_pwm_settings_init(void) {}
#endif

static int input_motion_pwm_update_and_save(void) {
    input_motion_pwm_settings_init();

    if (!state.on || state.brightness == 0) {
        input_motion_pwm_off_all();
    }

#if IS_ENABLED(CONFIG_SETTINGS)
    int ret =
        k_work_reschedule(&input_motion_pwm_save_work, K_MSEC(CONFIG_ZMK_SETTINGS_SAVE_DEBOUNCE));
    return MIN(ret, 0);
#else
    return 0;
#endif
}

int zmk_input_motion_pwm_on(void) {
    state.brightness = MAX(state.brightness, CONFIG_ZMK_INPUT_MOTION_PWM_BRT_STEP);
    state.on = true;
    return input_motion_pwm_update_and_save();
}

int zmk_input_motion_pwm_off(void) {
    state.on = false;
    return input_motion_pwm_update_and_save();
}

int zmk_input_motion_pwm_toggle(void) {
    return state.on ? zmk_input_motion_pwm_off() : zmk_input_motion_pwm_on();
}

bool zmk_input_motion_pwm_is_on(void) { return state.on; }

int zmk_input_motion_pwm_set_brt(uint8_t brightness) {
    state.brightness = MIN(brightness, BRT_MAX);
    state.on = (state.brightness > 0);
    return input_motion_pwm_update_and_save();
}

uint8_t zmk_input_motion_pwm_get_brt(void) { return state.on ? state.brightness : 0; }

uint8_t zmk_input_motion_pwm_calc_brt(int direction) {
    int brt = state.brightness + (direction * CONFIG_ZMK_INPUT_MOTION_PWM_BRT_STEP);
    return CLAMP(brt, 0, BRT_MAX);
}

uint8_t zmk_input_motion_pwm_calc_brt_cycle(void) {
    if (state.brightness == BRT_MAX) {
        return 0;
    }

    return zmk_input_motion_pwm_calc_brt(1);
}

#if IS_ENABLED(CONFIG_SETTINGS)
static int input_motion_pwm_settings_load_cb(const char *name, size_t len, settings_read_cb read_cb,
                                             void *cb_arg) {
    const char *next;
    if (settings_name_steq(name, "state", &next) && !next) {
        if (len != sizeof(state)) {
            return -EINVAL;
        }

        int rc = read_cb(cb_arg, &state, sizeof(state));
        return MIN(rc, 0);
    }

    return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(input_motion_pwm, "input_motion_pwm", NULL,
                               input_motion_pwm_settings_load_cb, NULL, NULL);
#endif

#define INPUT_MOTION_PWM_INPUT_DEVICE(n)                                                           \
    COND_CODE_1(DT_INST_NODE_HAS_PROP(n, device), (DEVICE_DT_GET(DT_INST_PHANDLE(n, device))),     \
                (NULL))

#define INPUT_MOTION_PWM_INST(n)                                                                   \
    static const uint16_t input_motion_pwm_codes_##n[] = DT_INST_PROP(n, input_codes);             \
                                                                                                    \
    static void input_motion_pwm_leak_##n(struct k_work *work) {                                   \
        input_motion_pwm_leak(DEVICE_DT_INST_GET(n));                                              \
    }                                                                                               \
                                                                                                    \
    static void input_motion_pwm_handler_##n(struct input_event *evt) {                            \
        const struct device *dev = DEVICE_DT_INST_GET(n);                                          \
        const struct input_motion_pwm_config *config = dev->config;                                \
        struct input_motion_pwm_data *data = dev->data;                                            \
                                                                                                    \
        if (evt->type != INPUT_EV_REL || evt->value == 0 ||                                        \
            !input_motion_pwm_code_matches(config, evt->code)) {                                  \
            return;                                                                                 \
        }                                                                                           \
                                                                                                    \
        if (zmk_input_motion_pwm_get_brt() == 0) {                                                 \
            return;                                                                                 \
        }                                                                                           \
                                                                                                    \
        uint32_t fill = input_motion_pwm_calc_fill(config, evt->value);                            \
        if (fill == 0) {                                                                            \
            return;                                                                                 \
        }                                                                                           \
                                                                                                    \
        uint32_t room = config->bucket_capacity - data->bucket_level;                              \
        data->bucket_level += MIN(fill, room);                                                      \
        if (input_motion_pwm_apply_bucket(dev) < 0) {                                              \
            return;                                                                                 \
        }                                                                                           \
                                                                                                    \
        k_work_reschedule(&data->leak_work, K_MSEC(config->bucket_leak_interval_ms));              \
    }                                                                                               \
                                                                                                    \
    static int input_motion_pwm_init_##n(const struct device *dev) {                               \
        const struct input_motion_pwm_config *config = dev->config;                                \
        struct input_motion_pwm_data *data = dev->data;                                            \
                                                                                                    \
        BUILD_ASSERT(DT_INST_PROP(n, bucket_capacity) > 0,                                         \
                     "zmk,input-motion-pwm bucket-capacity must be > 0");                         \
        BUILD_ASSERT(DT_INST_PROP(n, bucket_leak_interval_ms) > 0,                                 \
                     "zmk,input-motion-pwm bucket-leak-interval-ms must be > 0");                 \
        BUILD_ASSERT(DT_INST_PROP(n, bucket_leak_per_interval) > 0,                                \
                     "zmk,input-motion-pwm bucket-leak-per-interval must be > 0");                \
                                                                                                    \
        if (!pwm_is_ready_dt(&config->pwm)) {                                                      \
            LOG_ERR("Motion PWM device is not ready");                                            \
            return -ENODEV;                                                                        \
        }                                                                                           \
                                                                                                    \
        k_work_init_delayable(&data->leak_work, input_motion_pwm_leak_##n);                        \
        input_motion_pwm_settings_init();                                                          \
        return input_motion_pwm_set(dev, 0);                                                       \
    }                                                                                               \
                                                                                                    \
    static const struct input_motion_pwm_config input_motion_pwm_config_##n = {                    \
        .pwm = PWM_DT_SPEC_GET(DT_DRV_INST(n)),                                                    \
        .input_codes = input_motion_pwm_codes_##n,                                                 \
        .input_codes_len = ARRAY_SIZE(input_motion_pwm_codes_##n),                                 \
        .bucket_capacity = DT_INST_PROP(n, bucket_capacity),                                       \
        .motion_bucket_fill_scale = DT_INST_PROP(n, motion_bucket_fill_scale),                     \
        .motion_bucket_fill_min = DT_INST_PROP(n, motion_bucket_fill_min),                         \
        .motion_bucket_fill_max = DT_INST_PROP(n, motion_bucket_fill_max),                         \
        .bucket_leak_interval_ms = DT_INST_PROP(n, bucket_leak_interval_ms),                       \
        .bucket_leak_per_interval = DT_INST_PROP(n, bucket_leak_per_interval),                     \
        .bucket_leak_extra_at_full = DT_INST_PROP(n, bucket_leak_extra_at_full),                   \
        .force_smoothing = DT_INST_PROP(n, force_smoothing),                                       \
    };                                                                                              \
                                                                                                    \
    static struct input_motion_pwm_data input_motion_pwm_data_##n;                                 \
                                                                                                    \
    DEVICE_DT_INST_DEFINE(n, input_motion_pwm_init_##n, NULL, &input_motion_pwm_data_##n,          \
                          &input_motion_pwm_config_##n, POST_KERNEL,                              \
                          CONFIG_ZMK_INPUT_MOTION_PWM_INIT_PRIORITY, NULL);                        \
                                                                                                    \
    INPUT_CALLBACK_DEFINE(INPUT_MOTION_PWM_INPUT_DEVICE(n), input_motion_pwm_handler_##n);

DT_INST_FOREACH_STATUS_OKAY(INPUT_MOTION_PWM_INST)
