/*
 * Copyright (c) 2026 The module-tester contributors
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

int zmk_input_motion_pwm_on(void);
int zmk_input_motion_pwm_off(void);
int zmk_input_motion_pwm_toggle(void);
bool zmk_input_motion_pwm_is_on(void);

int zmk_input_motion_pwm_set_brt(uint8_t brightness);
uint8_t zmk_input_motion_pwm_get_brt(void);
uint8_t zmk_input_motion_pwm_calc_brt(int direction);
uint8_t zmk_input_motion_pwm_calc_brt_cycle(void);
