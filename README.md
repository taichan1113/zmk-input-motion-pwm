# zmk-input-motion-pwm

A small ZMK module that pulses a PWM output when matching Zephyr input events are received.
It is intended for feedback LEDs that should light briefly when a pointing device, such as a trackball, reports motion.

The module provides:

- `zmk,input-motion-pwm`: a devicetree driver node that listens for input events and drives a PWM output.
- `zmk,behavior-input-motion-pwm`: an optional keymap behavior for changing the motion LED brightness at runtime.
- `&mbl`: a suggested behavior label for the brightness behavior in your keyboard overlay.

## Installation

Add this module to your ZMK user config `config/west.yml`.
The example below follows the same style as a typical module-tester config manifest:

```yaml
manifest:
  remotes:
    - name: zmkfirmware
      url-base: https://github.com/zmkfirmware
    - name: BP
      url-base: https://github.com/taichan1113

  projects:
    - name: zmk
      remote: zmkfirmware
      revision: v0.3
      import: app/west.yml

    - name: zmk-input-motion-pwm
      remote: BP
      revision: main

  self:
    path: config
```

Then update your workspace:

```sh
west update zmk-input-motion-pwm
```

## Devicetree Usage

In your keyboard, shield, or snippet overlay, include the PWM and input event bindings:

```dts
#include <zephyr/dt-bindings/pwm/pwm.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>
```

Define the PWM pinctrl and enable the PWM peripheral for your board.
For example, on an nRF52840 board using `pwm0` channel 0 on `P0.28`:

```dts
&pinctrl {
    pwm0_motion_default: pwm0_motion_default {
        group1 {
            psels = <NRF_PSEL(PWM_OUT0, 0, 28)>;
        };
    };

    pwm0_motion_sleep: pwm0_motion_sleep {
        group1 {
            psels = <NRF_PSEL(PWM_OUT0, 0, 28)>;
            low-power-enable;
        };
    };
};

&pwm0 {
    status = "okay";
    pinctrl-0 = <&pwm0_motion_default>;
    pinctrl-1 = <&pwm0_motion_sleep>;
    pinctrl-names = "default", "sleep";
};
```

Add a `zmk,input-motion-pwm` node:

```dts
/ {
    pwm_motion: pwm-motion {
        compatible = "zmk,input-motion-pwm";
        device = <&trackball>;
        pwms = <&pwm0 0 PWM_MSEC(10) PWM_POLARITY_NORMAL>;
        input-codes = <INPUT_REL_X INPUT_REL_Y>;
        force = <30>;
        duration-ms = <50>;
    };
};
```

If your reusable snippet must work with several pointing-device snippets that use different labels, omit `device`. In that case, the driver reacts to matching `input-codes` from any input device.

### Properties

- `pwms`: Required. PWM output used for the LED or feedback device.
- `input-codes`: Required. Relative input event codes that trigger the PWM pulse, such as `INPUT_REL_X` and `INPUT_REL_Y`.
- `force`: Optional. Initial brightness/duty percentage. Defaults to `100` if omitted.
- `duration-ms`: Optional. Pulse duration after each matching input event. Defaults to `50` if omitted.
- `device`: Optional. Input device phandle to listen to, such as `device = <&trackball>;`. If omitted, all input devices are monitored.

## Runtime Brightness Behavior

To change brightness from a keymap, define the behavior in your overlay:

```dts
/ {
    behaviors {
        // Behavior labels invoked on peripherals should be 8 characters or fewer.
        mbl: motbl {
            compatible = "zmk,behavior-input-motion-pwm";
            #binding-cells = <2>;
            display-name = "Motion Backlight";
        };
    };
};
```

This behavior accepts the same action defines as ZMK backlight:

```dts
#include <dt-bindings/zmk/backlight.h>
```

Example keymap bindings:

```dts
bindings = <&mbl BL_CYCLE>;
bindings = <&mbl BL_INC>;
bindings = <&mbl BL_DEC>;
bindings = <&mbl BL_TOG>;
bindings = <&mbl BL_ON>;
bindings = <&mbl BL_OFF>;
bindings = <&mbl BL_SET 30>;
```

Supported actions:

- `BL_ON`
- `BL_OFF`
- `BL_TOG`
- `BL_INC`
- `BL_DEC`
- `BL_CYCLE`
- `BL_SET <brightness>`

Brightness is stored through ZMK settings when `CONFIG_SETTINGS` is enabled.
The brightness step for `BL_INC`, `BL_DEC`, and `BL_CYCLE` is controlled by:

```conf
CONFIG_ZMK_INPUT_MOTION_PWM_BRT_STEP=10
```

## Example: Module Tester Snippet

A snippet can contain the full device setup and the optional behavior:
This example assumes the pointing-device snippet exposes a `trackball` label, such as `trackball: trackball@0`.

```dts
#include <zephyr/dt-bindings/pwm/pwm.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>

/ {
    behaviors {
        mbl: motbl {
            compatible = "zmk,behavior-input-motion-pwm";
            #binding-cells = <2>;
            display-name = "Motion Backlight";
        };
    };

    pwm_hog_power_motion: pwm-hog-power-motion {
        compatible = "zmk,input-motion-pwm";
        device = <&trackball>;
        pwms = <&pwm0 0 PWM_MSEC(10) PWM_POLARITY_NORMAL>;
        input-codes = <INPUT_REL_X INPUT_REL_Y>;
        force = <30>;
        duration-ms = <50>;
    };
};
```

And the build entry can combine this snippet with a pointing-device snippet:

```yaml
include:
  - board: seeeduino_xiao_ble
    shield: module_tester
    snippet: trackball_pmw3610_alt pwm_led_hog_power_motion
    artifact-name: module_tester_trackball_pmw3610_alt_pwm_motion
```

---

# zmk-input-motion-pwm 日本語

Zephyr input event を検知して、PWM 出力を短時間だけオンにするための小さな ZMK module です。
トラックボールなどの pointing device が移動を報告したときに、フィードバック用 LED を一瞬点灯させる用途を想定しています。

この module は次の機能を提供します。

- `zmk,input-motion-pwm`: input event を監視し、PWM 出力を駆動する devicetree driver node
- `zmk,behavior-input-motion-pwm`: motion LED の輝度を keymap から runtime 変更するための任意 behavior
- `&mbl`: brightness behavior の推奨ラベル例

## インストール

ZMK user config の `config/west.yml` に、この module を追加します。
以下は module-tester の manifest と同じ体裁の例です。

```yaml
manifest:
  remotes:
    - name: zmkfirmware
      url-base: https://github.com/zmkfirmware
    - name: BP
      url-base: https://github.com/taichan1113

  projects:
    - name: zmk
      remote: zmkfirmware
      revision: v0.3
      import: app/west.yml

    - name: zmk-input-motion-pwm
      remote: BP
      revision: main

  self:
    path: config
```

追加後、workspace を更新します。

```sh
west update zmk-input-motion-pwm
```

## Devicetree での使い方

keyboard、shield、または snippet の overlay で PWM と input event の binding を include します。

```dts
#include <zephyr/dt-bindings/pwm/pwm.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>
```

使用するボードに合わせて PWM pinctrl を定義し、PWM peripheral を有効化します。
例えば nRF52840 系ボードで `pwm0` channel 0 を `P0.28` に出す場合は次のようになります。

```dts
&pinctrl {
    pwm0_motion_default: pwm0_motion_default {
        group1 {
            psels = <NRF_PSEL(PWM_OUT0, 0, 28)>;
        };
    };

    pwm0_motion_sleep: pwm0_motion_sleep {
        group1 {
            psels = <NRF_PSEL(PWM_OUT0, 0, 28)>;
            low-power-enable;
        };
    };
};

&pwm0 {
    status = "okay";
    pinctrl-0 = <&pwm0_motion_default>;
    pinctrl-1 = <&pwm0_motion_sleep>;
    pinctrl-names = "default", "sleep";
};
```

`zmk,input-motion-pwm` node を追加します。

```dts
/ {
    pwm_motion: pwm-motion {
        compatible = "zmk,input-motion-pwm";
        device = <&trackball>;
        pwms = <&pwm0 0 PWM_MSEC(10) PWM_POLARITY_NORMAL>;
        input-codes = <INPUT_REL_X INPUT_REL_Y>;
        force = <30>;
        duration-ms = <50>;
    };
};
```

複数の pointing-device snippet と組み合わせる汎用 snippet では、各 snippet の label に依存しないよう `device` を省略できます。その場合、指定した `input-codes` に一致する event であれば、どの input device から来ても反応します。

### プロパティ

- `pwms`: 必須。LED や feedback device に使う PWM 出力です。
- `input-codes`: 必須。PWM pulse のトリガーにする relative input event code です。例: `INPUT_REL_X`, `INPUT_REL_Y`
- `force`: 任意。初期輝度、つまり duty 比のパーセント値です。省略時は `100` です。
- `duration-ms`: 任意。検知後に PWM をオンにしておく時間です。省略時は `50` です。
- `device`: 任意。監視対象の input device phandle です。例: `device = <&trackball>;`。省略すると全 input device を監視します。

## Runtime 輝度変更 behavior

keymap から輝度を変更したい場合は、overlay に behavior を定義します。

```dts
/ {
    behaviors {
        // peripheral 側でも呼ばれる behavior label は 8 文字以下が安全です。
        mbl: motbl {
            compatible = "zmk,behavior-input-motion-pwm";
            #binding-cells = <2>;
            display-name = "Motion Backlight";
        };
    };
};
```

この behavior は ZMK backlight と同じ action define を受け取れます。

```dts
#include <dt-bindings/zmk/backlight.h>
```

keymap binding の例です。

```dts
bindings = <&mbl BL_CYCLE>;
bindings = <&mbl BL_INC>;
bindings = <&mbl BL_DEC>;
bindings = <&mbl BL_TOG>;
bindings = <&mbl BL_ON>;
bindings = <&mbl BL_OFF>;
bindings = <&mbl BL_SET 30>;
```

対応 action は次の通りです。

- `BL_ON`
- `BL_OFF`
- `BL_TOG`
- `BL_INC`
- `BL_DEC`
- `BL_CYCLE`
- `BL_SET <brightness>`

`CONFIG_SETTINGS` が有効な場合、変更後の輝度は ZMK settings に保存されます。
`BL_INC`、`BL_DEC`、`BL_CYCLE` の変化量は次の Kconfig で変更できます。

```conf
CONFIG_ZMK_INPUT_MOTION_PWM_BRT_STEP=10
```

## 例: Module Tester Snippet

snippet 側に device 設定と任意の behavior をまとめて置けます。
この例は、pointing-device snippet 側に `trackball: trackball@0` のような `trackball` label がある前提です。

```dts
#include <zephyr/dt-bindings/pwm/pwm.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>

/ {
    behaviors {
        mbl: motbl {
            compatible = "zmk,behavior-input-motion-pwm";
            #binding-cells = <2>;
            display-name = "Motion Backlight";
        };
    };

    pwm_hog_power_motion: pwm-hog-power-motion {
        compatible = "zmk,input-motion-pwm";
        device = <&trackball>;
        pwms = <&pwm0 0 PWM_MSEC(10) PWM_POLARITY_NORMAL>;
        input-codes = <INPUT_REL_X INPUT_REL_Y>;
        force = <30>;
        duration-ms = <50>;
    };
};
```

build entry では、pointing device の snippet とこの snippet を組み合わせます。

```yaml
include:
  - board: seeeduino_xiao_ble
    shield: module_tester
    snippet: trackball_pmw3610_alt pwm_led_hog_power_motion
    artifact-name: module_tester_trackball_pmw3610_alt_pwm_motion
```
