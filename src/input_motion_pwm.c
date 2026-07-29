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
#define FADE_STEP_MS 10

struct input_motion_pwm_config {
    struct pwm_dt_spec pwm;
    const uint16_t *input_codes;
    size_t input_codes_len;
    uint8_t force;
    uint32_t duration_ms;
    uint32_t fade_ms;
    uint8_t motion_force_min;
    uint8_t motion_force_max;
    uint32_t motion_force_scale;
    uint32_t motion_force_hold_ms;
    uint32_t motion_force_smoothing;
};

struct input_motion_pwm_data {
    struct k_work_delayable off_work;
    struct k_work_delayable fade_work;
    uint8_t fade_start_brightness;
    uint32_t fade_step;
    uint8_t motion_brightness;
    uint8_t motion_force;
    int64_t motion_force_hold_until;
};

struct input_motion_pwm_state {
    uint8_t brightness;
    bool on;
};

static struct input_motion_pwm_state state = {.brightness = DT_INST_PROP(0, force),
                                              .on = (DT_INST_PROP(0, force) > 0)};

static int input_motion_pwm_set(const struct device *dev, uint8_t force) {
    const struct input_motion_pwm_config *config = dev->config;
    force = MIN(force, 100);
    uint32_t pulse = ((uint64_t)config->pwm.period * force) / 100;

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

static uint8_t input_motion_pwm_calc_dynamic_force(const struct input_motion_pwm_config *config,
                                                   int32_t value) {
    uint32_t magnitude = value < 0 ? (uint32_t)(-(int64_t)value) : (uint32_t)value;
    uint32_t scaled_force = MIN((uint64_t)magnitude * config->motion_force_scale, UINT32_MAX);
    uint8_t min_force = MIN(config->motion_force_min, config->motion_force_max);

    return CLAMP(scaled_force, min_force, config->motion_force_max);
}

static uint8_t input_motion_pwm_smooth_force(const struct input_motion_pwm_config *config,
                                             const struct input_motion_pwm_data *data,
                                             uint8_t force) {
    if (config->motion_force_smoothing == 0 || data->motion_force == 0) {
        return force;
    }

    uint32_t weight = config->motion_force_smoothing;
    return (((uint32_t)data->motion_force * weight) + force) / (weight + 1);
}

static uint8_t input_motion_pwm_hold_force(const struct input_motion_pwm_config *config,
                                           const struct input_motion_pwm_data *data, uint8_t force,
                                           int64_t now) {
    if (config->motion_force_hold_ms == 0 || force >= data->motion_force ||
        now >= data->motion_force_hold_until) {
        return force;
    }

    return data->motion_force;
}

static uint8_t input_motion_pwm_calc_motion_brightness(const struct input_motion_pwm_config *config,
                                                       struct input_motion_pwm_data *data,
                                                       uint8_t brightness, int32_t value) {
    if (config->motion_force_scale == 0) {
        return brightness;
    }

    int64_t now = k_uptime_get();
    uint8_t force = input_motion_pwm_calc_dynamic_force(config, value);
    force = input_motion_pwm_hold_force(config, data, force, now);
    force = input_motion_pwm_smooth_force(config, data, force);

    if (force > data->motion_force || now >= data->motion_force_hold_until) {
        data->motion_force_hold_until = now + config->motion_force_hold_ms;
    }
    data->motion_force = force;

    return ((uint32_t)brightness * force) / 100;
}

static uint32_t input_motion_pwm_fade_steps(uint32_t fade_ms) {
    if (fade_ms == 0) {
        return 0;
    }

    return MAX(1U, (fade_ms + FADE_STEP_MS - 1) / FADE_STEP_MS);
}

static uint32_t input_motion_pwm_fade_step_ms(uint32_t fade_ms) {
    uint32_t steps = input_motion_pwm_fade_steps(fade_ms);

    if (steps == 0) {
        return 0;
    }

    return MAX(1U, (fade_ms + steps - 1) / steps);
}

#define INPUT_MOTION_PWM_OFF_INST(n)                                                              \
    do {                                                                                           \
        const struct device *dev = DEVICE_DT_INST_GET(n);                                          \
        struct input_motion_pwm_data *data = dev->data;                                            \
        k_work_cancel_delayable(&data->off_work);                                                  \
        k_work_cancel_delayable(&data->fade_work);                                                 \
        data->motion_force = 0;                                                                    \
        data->motion_force_hold_until = 0;                                                         \
        int err = input_motion_pwm_set(dev, 0);                                                     \
        if (err < 0) {                                                                             \
            LOG_WRN("Failed to turn off motion PWM: %d", err);                                     \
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
    static const uint16_t input_motion_pwm_codes_##n[] = DT_INST_PROP(n, input_codes);              \
                                                                                                   \
    static void input_motion_pwm_off_##n(struct k_work *work) {                                    \
        const struct device *dev = DEVICE_DT_INST_GET(n);                                          \
        const struct input_motion_pwm_config *config = dev->config;                                \
        struct input_motion_pwm_data *data = dev->data;                                            \
                                                                                                   \
        if (config->fade_ms == 0) {                                                                \
            input_motion_pwm_set(dev, 0);                                                          \
            return;                                                                                \
        }                                                                                          \
                                                                                                   \
        data->fade_start_brightness = data->motion_brightness;                                     \
        data->fade_step = 0;                                                                       \
        if (data->fade_start_brightness == 0) {                                                    \
            input_motion_pwm_set(dev, 0);                                                          \
            return;                                                                                \
        }                                                                                          \
                                                                                                   \
        k_work_reschedule(&data->fade_work,                                                        \
                          K_MSEC(input_motion_pwm_fade_step_ms(config->fade_ms)));                 \
    }                                                                                              \
                                                                                                   \
    static void input_motion_pwm_fade_##n(struct k_work *work) {                                   \
        const struct device *dev = DEVICE_DT_INST_GET(n);                                          \
        const struct input_motion_pwm_config *config = dev->config;                                \
        struct input_motion_pwm_data *data = dev->data;                                            \
        uint32_t steps = input_motion_pwm_fade_steps(config->fade_ms);                             \
                                                                                                   \
        data->fade_step++;                                                                         \
        if (data->fade_step >= steps) {                                                            \
            input_motion_pwm_set(dev, 0);                                                          \
            return;                                                                                \
        }                                                                                          \
                                                                                                   \
        uint32_t brightness =                                                                      \
            ((uint32_t)data->fade_start_brightness * (steps - data->fade_step)) / steps;           \
        int err = input_motion_pwm_set(dev, MAX(brightness, 1U));                                  \
        if (err < 0) {                                                                             \
            LOG_WRN("Failed to fade motion PWM: %d", err);                                        \
            return;                                                                                \
        }                                                                                          \
                                                                                                   \
        k_work_reschedule(&data->fade_work,                                                        \
                          K_MSEC(input_motion_pwm_fade_step_ms(config->fade_ms)));                 \
    }                                                                                              \
                                                                                                   \
    static void input_motion_pwm_handler_##n(struct input_event *evt) {                            \
        const struct device *dev = DEVICE_DT_INST_GET(n);                                          \
        const struct input_motion_pwm_config *config = dev->config;                                \
        struct input_motion_pwm_data *data = dev->data;                                            \
                                                                                                   \
        if (evt->type != INPUT_EV_REL || evt->value == 0 ||                                        \
            !input_motion_pwm_code_matches(config, evt->code)) {                                   \
            return;                                                                                \
        }                                                                                          \
                                                                                                   \
        uint8_t brightness = zmk_input_motion_pwm_get_brt();                                       \
        if (brightness == 0) {                                                                      \
            return;                                                                                \
        }                                                                                          \
                                                                                                   \
        brightness = input_motion_pwm_calc_motion_brightness(config, data, brightness, evt->value); \
        if (brightness == 0) {                                                                      \
            k_work_cancel_delayable(&data->fade_work);                                             \
            data->motion_brightness = 0;                                                           \
            input_motion_pwm_set(dev, 0);                                                          \
            return;                                                                                \
        }                                                                                          \
                                                                                                   \
        data->motion_brightness = brightness;                                                       \
        k_work_cancel_delayable(&data->fade_work);                                                 \
        int err = input_motion_pwm_set(dev, brightness);                                           \
        if (err < 0) {                                                                             \
            LOG_WRN("Failed to set motion PWM: %d", err);                                         \
            return;                                                                                \
        }                                                                                          \
                                                                                                   \
        k_work_reschedule(&data->off_work, K_MSEC(config->duration_ms));                           \
    }                                                                                              \
                                                                                                   \
    static int input_motion_pwm_init_##n(const struct device *dev) {                               \
        const struct input_motion_pwm_config *config = dev->config;                                \
        struct input_motion_pwm_data *data = dev->data;                                            \
                                                                                                   \
        if (!pwm_is_ready_dt(&config->pwm)) {                                                      \
            LOG_ERR("Motion PWM device is not ready");                                             \
            return -ENODEV;                                                                        \
        }                                                                                          \
                                                                                                   \
        k_work_init_delayable(&data->off_work, input_motion_pwm_off_##n);                          \
        k_work_init_delayable(&data->fade_work, input_motion_pwm_fade_##n);                        \
        input_motion_pwm_settings_init();                                                          \
        return input_motion_pwm_set(dev, 0);                                                       \
    }                                                                                              \
                                                                                                   \
    static const struct input_motion_pwm_config input_motion_pwm_config_##n = {                     \
        .pwm = PWM_DT_SPEC_GET(DT_DRV_INST(n)),                                                    \
        .input_codes = input_motion_pwm_codes_##n,                                                 \
        .input_codes_len = ARRAY_SIZE(input_motion_pwm_codes_##n),                                  \
        .force = DT_INST_PROP(n, force),                                                           \
        .duration_ms = DT_INST_PROP(n, duration_ms),                                               \
        .fade_ms = DT_INST_PROP(n, fade_ms),                                                       \
        .motion_force_min = DT_INST_PROP(n, motion_force_min),                                     \
        .motion_force_max = DT_INST_PROP(n, motion_force_max),                                     \
        .motion_force_scale = DT_INST_PROP(n, motion_force_scale),                                 \
        .motion_force_hold_ms = DT_INST_PROP(n, motion_force_hold_ms),                             \
        .motion_force_smoothing = DT_INST_PROP(n, motion_force_smoothing),                         \
    };                                                                                             \
                                                                                                   \
    static struct input_motion_pwm_data input_motion_pwm_data_##n;                                  \
                                                                                                   \
    DEVICE_DT_INST_DEFINE(n, input_motion_pwm_init_##n, NULL, &input_motion_pwm_data_##n,           \
                          &input_motion_pwm_config_##n, POST_KERNEL,                               \
                          CONFIG_ZMK_INPUT_MOTION_PWM_INIT_PRIORITY, NULL);                        \
                                                                                                   \
    INPUT_CALLBACK_DEFINE(INPUT_MOTION_PWM_INPUT_DEVICE(n), input_motion_pwm_handler_##n);

DT_INST_FOREACH_STATUS_OKAY(INPUT_MOTION_PWM_INST)
