# zmk-input-motion-pwm

[English](#english) | [日本語](#japanese)

<a id="english"></a>

A small ZMK module that pulses a PWM output when matching Zephyr input events are received.
It is intended for feedback LEDs that should light briefly when a pointing device, such as a trackball, reports motion.

The module provides:

- `zmk,input-motion-pwm`: a devicetree driver node that listens for input events and drives a PWM output.
- `zmk,behavior-input-motion-pwm`: an optional keymap behavior for changing the motion LED brightness at runtime.
- `&mbl`: a suggested behavior label for the brightness behavior in your keyboard overlay.

## Installation

Add this module to your ZMK user config `config/west.yml`.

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

Then update your workspace (if you use a zmk-workspace style setup):

```sh
west update zmk-input-motion-pwm
```

## Persistent Settings

Runtime brightness changes are saved only when Zephyr settings are enabled.
Add this to your keyboard, shield, or snippet `.conf` file if your firmware does not already enable settings:

```conf
CONFIG_SETTINGS=y
```

The module stores the current on/off state and brightness percentage. If settings are disabled, the firmware starts from the `force` value in devicetree on each boot.

See the ZMK Persistent Settings documentation for how ZMK stores settings, when they are saved, and how persisted settings can be cleared:

- https://zmk.dev/docs/config/settings

ZMK debounces settings writes before committing them to flash. On ZMK v0.3, the default is typically `60000` ms, so a brightness change may be lost if power is switched off immediately after pressing `BL_INC`, `BL_DEC`, `BL_CYCLE`, or `BL_SET`.
Set a shorter debounce interval if you want brightness changes to persist sooner:

```conf
CONFIG_ZMK_SETTINGS_SAVE_DEBOUNCE=1000
```

This setting affects all ZMK settings saves, not only this module. Lower values persist changes sooner, but may increase flash writes if settings are changed repeatedly.

## Devicetree Usage

In your keyboard or shield overlay, include the PWM and input event bindings:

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
        fade-ms = <150>;
        motion-force-min = <10>;
        motion-force-max = <100>;
        motion-force-scale = <4>;
        motion-force-hold-ms = <80>;
        motion-force-smoothing = <2>;
    };
};
```

If your overlay should work with several pointing devices that use different node labels, omit `device`. In that case, the driver reacts to matching `input-codes` from any input device.

### Properties

- `pwms`: Required. PWM output used for the LED or feedback device.
- `input-codes`: Required. Relative input event codes that trigger the PWM pulse, such as `INPUT_REL_X` and `INPUT_REL_Y`.
- `force`: Optional. Initial brightness/duty percentage. Defaults to `100` if omitted.
- `duration-ms`: Optional. Pulse duration after each matching input event. Defaults to `50` if omitted.
- `fade-ms`: Optional. Fade-out duration after `duration-ms` expires. Defaults to `0` if omitted, which turns the PWM output off immediately.
- `motion-force-min`: Optional. Minimum dynamic force percentage when `motion-force-scale` is non-zero. Defaults to `0`.
- `motion-force-max`: Optional. Maximum dynamic force percentage when `motion-force-scale` is non-zero. Defaults to `100`.
- `motion-force-scale`: Optional. Multiplier applied to `abs(value)` from the input event. Defaults to `0`, which disables dynamic force and keeps the previous fixed-brightness behavior.
- `motion-force-hold-ms`: Optional. Time to hold the previous higher dynamic force before allowing it to drop. Defaults to `0`.
- `motion-force-smoothing`: Optional. Weight of the previous dynamic force when smoothing changes. Defaults to `0`, which disables smoothing. For example, `2` means roughly two parts previous value and one part current value.
- `device`: Optional. Input device phandle to listen to, such as `device = <&trackball>;`. If omitted, all input devices are monitored.

When dynamic force is enabled, each matching motion event uses:

```text
dynamic force = clamp(abs(value) * motion-force-scale, motion-force-min, motion-force-max)
actual duty = runtime brightness * dynamic force / 100
```

This keeps `BL_INC`, `BL_DEC`, `BL_CYCLE`, and `BL_SET` useful as an overall brightness control while allowing larger motion reports to pulse brighter.
If the LED flickers because individual input event values vary too much, increase `motion-force-hold-ms` to keep bright pulses from dropping immediately, or increase `motion-force-smoothing` to soften changes between events.

## Runtime Brightness Behavior

To use the same action defines as ZMK backlight, include the backlight binding:

```dts
#include <dt-bindings/zmk/backlight.h>
```

Then define the behavior in your `.keymap`:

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

The default value is `10`.

## Example: Keyboard Or Shield Overlay

Your keyboard or shield overlay can contain the full device setup and the optional behavior.
This example assumes the pointing device exposes a `trackball` label, such as `trackball: trackball`.

```dts
#include <zephyr/dt-bindings/pwm/pwm.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>
#include <dt-bindings/zmk/backlight.h>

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
        fade-ms = <150>;
        motion-force-min = <10>;
        motion-force-max = <100>;
        motion-force-scale = <4>;
        motion-force-hold-ms = <80>;
        motion-force-smoothing = <2>;
    };
};
```

---

<a id="japanese"></a>

# zmk-input-motion-pwm 日本語

Zephyr input event を検知して、PWM 出力を短時間だけオンにするための小さな ZMK module です。
トラックボールなどの pointing device が移動を報告したときに、フィードバック用 LED を一瞬点灯させる用途を想定しています。

この module は次の機能を提供します。

- `zmk,input-motion-pwm`: input event を監視し、PWM 出力を駆動する devicetree driver node
- `zmk,behavior-input-motion-pwm`: motion LED の輝度を keymap から runtime 変更するための任意 behavior
- `&mbl`: brightness behavior の推奨ラベル例

## インストール

ZMK user config の `config/west.yml` に、この module を追加します。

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

追加後、workspace を更新します(zmk-workspaceを使用している場合)。

```sh
west update zmk-input-motion-pwm
```

## 設定の永続化

runtime に変更した輝度を保存するには、Zephyr settings を有効にする必要があります。
firmware 側でまだ settings が有効になっていない場合は、keyboard、shield、または snippet の `.conf` に次を追加します。

```conf
CONFIG_SETTINGS=y
```

この module は on/off 状態と輝度パーセント値を保存します。settings が無効な場合、起動するたびに devicetree の `force` の値から開始します。

ZMK settings の保存方法、保存タイミング、保存済み settings の消去方法については、ZMK の Persistent Settings documentation も参照してください。

- https://zmk.dev/docs/config/settings

ZMK は settings の flash 書き込みを debounce してから実行します。ZMK v0.3 では通常 `60000` ms がデフォルトなので、`BL_INC`、`BL_DEC`、`BL_CYCLE`、`BL_SET` を押してすぐ電源スイッチを OFF にすると、変更が保存されないことがあります。
変更を早めに保存したい場合は debounce 時間を短くします。

```conf
CONFIG_ZMK_SETTINGS_SAVE_DEBOUNCE=1000
```

この設定はこの module だけでなく、ZMK settings 全体の保存タイミングに影響します。小さい値にすると変更は早く保存されますが、settings を連続して変更した場合の flash 書き込み回数は増えやすくなります。

## Devicetree での使い方

keyboard または shield の overlay で PWM と input event の binding を include します。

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
        fade-ms = <150>;
        motion-force-min = <10>;
        motion-force-max = <100>;
        motion-force-scale = <4>;
        motion-force-hold-ms = <80>;
        motion-force-smoothing = <2>;
    };
};
```

複数の pointing device と組み合わせる overlay では、各 device node の label に依存しないよう `device` を省略できます。その場合、指定した `input-codes` に一致する event であれば、どの input device から来ても反応します。

### プロパティ

- `pwms`: 必須。LED や feedback device に使う PWM 出力です。
- `input-codes`: 必須。PWM pulse のトリガーにする relative input event code です。例: `INPUT_REL_X`, `INPUT_REL_Y`
- `force`: 任意。初期輝度、つまり duty 比のパーセント値です。省略時は `100` です。
- `duration-ms`: 任意。検知後に PWM をオンにしておく時間です。省略時は `50` です。
- `fade-ms`: 任意。`duration-ms` 経過後、PWM 出力を消灯までフェードアウトさせる時間です。省略時は `0` で、従来通りすぐ消灯します。
- `motion-force-min`: 任意。`motion-force-scale` が `0` 以外のときに使う dynamic force の最小値です。省略時は `0` です。
- `motion-force-max`: 任意。`motion-force-scale` が `0` 以外のときに使う dynamic force の最大値です。省略時は `100` です。
- `motion-force-scale`: 任意。input event の `abs(value)` に掛ける倍率です。省略時は `0` で、dynamic force は無効になり、従来通り固定輝度で動作します。
- `motion-force-hold-ms`: 任意。前回の高い dynamic force を、下げる前に保持する時間です。省略時は `0` です。
- `motion-force-smoothing`: 任意。dynamic force の変化をならすときの前回値の重みです。省略時は `0` で smoothing 無効です。例えば `2` なら、前回値をおおよそ 2、今回値を 1 の比率で混ぜます。
- `device`: 任意。監視対象の input device phandle です。例: `device = <&trackball>;`。省略すると全 input device を監視します。

Dynamic force が有効な場合、各 motion event では次の計算を使います。

```text
dynamic force = clamp(abs(value) * motion-force-scale, motion-force-min, motion-force-max)
actual duty = runtime brightness * dynamic force / 100
```

これにより、`BL_INC`、`BL_DEC`、`BL_CYCLE`、`BL_SET` は全体の輝度調整として使いつつ、motion report の値が大きいほど明るく pulse できます。
個々の input event の値がばらついて LED がチカチカする場合は、`motion-force-hold-ms` を増やすと明るい pulse がすぐ落ちにくくなり、`motion-force-smoothing` を増やすと event 間の変化がなだらかになります。

## Runtime 輝度変更 behavior

ZMK backlight と同じ action define を使うため、backlight binding を include します。

```dts
#include <dt-bindings/zmk/backlight.h>
```

keymap から輝度を変更したい場合は、`.keymap` に behavior を定義します。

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

また、`BL_INC`、`BL_DEC`、`BL_CYCLE` の変化量は次の Kconfig で変更できます。

```conf
CONFIG_ZMK_INPUT_MOTION_PWM_BRT_STEP=10
```

デフォルト値は `10` です。

## 例: Keyboard または Shield Overlay

keyboard または shield の overlay に、device 設定と任意の behavior をまとめて置けます。
この例は、pointing device 側に `trackball: trackball` のような `trackball` label がある前提です。

```dts
#include <zephyr/dt-bindings/pwm/pwm.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>
#include <dt-bindings/zmk/backlight.h>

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
        fade-ms = <150>;
        motion-force-min = <10>;
        motion-force-max = <100>;
        motion-force-scale = <4>;
        motion-force-hold-ms = <80>;
        motion-force-smoothing = <2>;
    };
};
```
