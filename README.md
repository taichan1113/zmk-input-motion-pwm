# zmk-input-motion-pwm

[English](#english) | [日本語](#japanese)

<a id="english"></a>

## English

`zmk-input-motion-pwm` drives a PWM output from relative input events, such as a
trackball's `INPUT_REL_X` and `INPUT_REL_Y` reports. It uses a leaky bucket:
motion adds activity to the bucket, and the PWM duty follows the bucket level as
it drains over time.

The module also provides `zmk,behavior-input-motion-pwm`, so an optional `&mbl`
behavior can set the overall brightness at runtime.

### Installation

Add the module to your ZMK config `config/west.yml`:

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

Then run `west update zmk-input-motion-pwm`.

### Brightness model

`force` is the initial overall brightness. `BL_SET`, `BL_INC`, and the other
`&mbl` actions change this runtime brightness. The bucket determines what
fraction of that maximum is used for each PWM output.

```text
fill = clamp(abs(input value) * motion-bucket-fill-scale,
             motion-bucket-fill-min, motion-bucket-fill-max)
bucket = min(bucket + fill, bucket-capacity)

leak = bucket-leak-per-interval
     + bucket-leak-extra-at-full * bucket / bucket-capacity
bucket = max(bucket - leak, 0)       // every bucket-leak-interval-ms

duty = runtime brightness * bucket / bucket-capacity
```

Motion events add to the bucket without postponing an already scheduled leak.
Consequently, filling and leaking continue concurrently while the pointing
device is moving.

`force-smoothing` mixes the previous non-zero PWM duty into the next one. A
value of `2` means approximately two parts previous duty and one part newly
calculated duty. Turning off the module or draining the bucket to zero always
turns the PWM output off immediately.

### Devicetree setup

Include the bindings, configure the board PWM pin and peripheral, then add a
node. This example uses `pwm0` channel 0 and a trackball labelled `trackball`.

```dts
#include <zephyr/dt-bindings/pwm/pwm.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>

/ {
    pwm_motion: pwm-motion {
        compatible = "zmk,input-motion-pwm";
        device = <&trackball>;
        pwms = <&pwm0 0 PWM_MSEC(10) PWM_POLARITY_NORMAL>;
        input-codes = <INPUT_REL_X INPUT_REL_Y>;

        force = <30>;
        bucket-capacity = <100>;
        motion-bucket-fill-scale = <4>;
        motion-bucket-fill-min = <1>;
        motion-bucket-fill-max = <30>;
        bucket-leak-interval-ms = <50>;
        bucket-leak-per-interval = <5>;
        bucket-leak-extra-at-full = <5>;
        force-smoothing = <2>;
    };
};
```

Omit `device` to listen to matching input codes from every input device.

### Properties

- `pwms`: Required PWM output.
- `input-codes`: Required relative input codes to monitor.
- `device`: Optional input-device phandle; omitted means all devices.
- `force`: Initial overall brightness in percent; default `100`.
- `bucket-capacity`: Maximum activity level; default `100`.
- `motion-bucket-fill-scale`: Multiplier for `abs(input value)`; default `1`.
  Set `0` to ignore motion events.
- `motion-bucket-fill-min` / `motion-bucket-fill-max`: Bounds for the activity
  added by one matching event; defaults `1` / `100`.
- `bucket-leak-interval-ms`: Time between decay steps; default `50`.
- `bucket-leak-per-interval`: Base activity removed per decay step; default `5`.
- `bucket-leak-extra-at-full`: Additional activity removed at a full bucket,
  scaled linearly by its current level; default `0`.
- `force-smoothing`: Weight of the previous non-zero PWM duty; default `0`.

Increase `motion-bucket-fill-scale` for a more responsive LED. Increase
`bucket-leak-per-interval` for a shorter tail. `bucket-leak-extra-at-full`
makes bright motion decay quickly while retaining a softer low-brightness tail.

### Deprecated properties

The former pulse model is no longer used. These accepted properties are marked
deprecated and have no effect: `duration-ms`, `fade-ms`, `motion-force-min`,
`motion-force-max`, `motion-force-scale`, `motion-force-hold-ms`, and
`motion-force-smoothing`.

### Runtime brightness behavior

Define the optional behavior after including the ZMK backlight action bindings:

```dts
#include <dt-bindings/zmk/backlight.h>

/ {
    behaviors {
        mbl: motbl {
            compatible = "zmk,behavior-input-motion-pwm";
            #binding-cells = <2>;
            display-name = "Motion Backlight";
        };
    };
};
```

Examples: `&mbl BL_SET 30`, `&mbl BL_INC`, `&mbl BL_DEC`, `&mbl BL_CYCLE`,
`&mbl BL_TOG`, `&mbl BL_ON`, and `&mbl BL_OFF`.

With `CONFIG_SETTINGS=y`, the on/off state and overall brightness are persisted.
`CONFIG_ZMK_INPUT_MOTION_PWM_BRT_STEP=10` controls the step used by
`BL_INC`, `BL_DEC`, and `BL_CYCLE`.

---

<a id="japanese"></a>

## 日本語

`zmk-input-motion-pwm` は、トラックボールの `INPUT_REL_X` / `INPUT_REL_Y`
などの相対 input event から PWM 出力を駆動する ZMK module です。leaky bucket
方式を使い、移動量を活動量として bucket に加算し、時間経過で減衰させます。

任意の `zmk,behavior-input-motion-pwm` を定義すると、`&mbl` から全体の輝度を
runtime に変更できます。

### 導入

ZMK config の `config/west.yml` に追加します。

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

追加後に `west update zmk-input-motion-pwm` を実行します。

### 輝度モデル

`force` は起動時の全体輝度です。`BL_SET`、`BL_INC` などの `&mbl` action は
この runtime 輝度を変更します。各 PWM 出力の duty は、bucket の残量に応じて
全体輝度の一部として決まります。

```text
fill = clamp(abs(input value) * motion-bucket-fill-scale,
             motion-bucket-fill-min, motion-bucket-fill-max)
bucket = min(bucket + fill, bucket-capacity)

leak = bucket-leak-per-interval
     + bucket-leak-extra-at-full * bucket / bucket-capacity
bucket = max(bucket - leak, 0)       // bucket-leak-interval-ms ごと

duty = runtime brightness * bucket / bucket-capacity
```

移動 event は bucket に加算しますが、すでに予約済みの leak を延期しません。
したがって pointing device の移動中も、加算と減衰は並行して継続します。

`force-smoothing` は、前回の非ゼロ duty を次の duty に混ぜます。例えば `2` は
前回値を約 2、今回の計算値を 1 の比率で使います。module を OFF にしたときと
bucket が空になったときは、必ず即時に 0% へ消灯します。

### Devicetree 設定

PWM の pin と peripheral をボードに合わせて設定したうえで、次の node を
追加します。ここでは `pwm0` channel 0 と `trackball` label を使用しています。

```dts
#include <zephyr/dt-bindings/pwm/pwm.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>

/ {
    pwm_motion: pwm-motion {
        compatible = "zmk,input-motion-pwm";
        device = <&trackball>;
        pwms = <&pwm0 0 PWM_MSEC(10) PWM_POLARITY_NORMAL>;
        input-codes = <INPUT_REL_X INPUT_REL_Y>;

        force = <30>;
        bucket-capacity = <100>;
        motion-bucket-fill-scale = <4>;
        motion-bucket-fill-min = <1>;
        motion-bucket-fill-max = <30>;
        bucket-leak-interval-ms = <50>;
        bucket-leak-per-interval = <5>;
        bucket-leak-extra-at-full = <5>;
        force-smoothing = <2>;
    };
};
```

`device` を省略すると、一致する `input-codes` を送る全 input device を監視します。

### パラメータ

- `pwms`: 必須。使用する PWM 出力。
- `input-codes`: 必須。監視する relative input code。
- `device`: 任意。監視する input device の phandle。省略時は全 device。
- `force`: 起動時の全体輝度（%）。既定値は `100`。
- `bucket-capacity`: 活動量 bucket の最大値。既定値は `100`。
- `motion-bucket-fill-scale`: `abs(input value)` に掛ける倍率。既定値は `1`。
  `0` を指定すると移動 event を無視します。
- `motion-bucket-fill-min` / `motion-bucket-fill-max`: 1 event で加える活動量の
  下限・上限。既定値は `1` / `100`。
- `bucket-leak-interval-ms`: 減衰を行う周期。既定値は `50`。
- `bucket-leak-per-interval`: 1周期に減らす基本活動量。既定値は `5`。
- `bucket-leak-extra-at-full`: bucket が満杯のときに追加で減らす活動量。
  現在の bucket 残量に比例します。既定値は `0`。
- `force-smoothing`: 前回の非ゼロ PWM duty の重み。既定値は `0`。

反応を速くするには `motion-bucket-fill-scale` を増やします。余韻を短くするには
`bucket-leak-per-interval` を増やします。`bucket-leak-extra-at-full` を設定すると、
高輝度では速く減衰し、低輝度ではやわらかい余韻を残せます。

### Deprecated パラメータ

従来の pulse / fade モデルは使用しません。次のプロパティは受理されますが
deprecated であり、実装上は無効です: `duration-ms`, `fade-ms`,
`motion-force-min`, `motion-force-max`, `motion-force-scale`,
`motion-force-hold-ms`, `motion-force-smoothing`。

### Runtime 輝度変更 behavior

ZMK backlight action binding を include してから、任意の behavior を定義します。

```dts
#include <dt-bindings/zmk/backlight.h>

/ {
    behaviors {
        mbl: motbl {
            compatible = "zmk,behavior-input-motion-pwm";
            #binding-cells = <2>;
            display-name = "Motion Backlight";
        };
    };
};
```

例: `&mbl BL_SET 30`、`&mbl BL_INC`、`&mbl BL_DEC`、`&mbl BL_CYCLE`、
`&mbl BL_TOG`、`&mbl BL_ON`、`&mbl BL_OFF`。

`CONFIG_SETTINGS=y` を有効にすると、on/off 状態と全体輝度を保存できます。
`BL_INC`、`BL_DEC`、`BL_CYCLE` の変化量は
`CONFIG_ZMK_INPUT_MOTION_PWM_BRT_STEP=10` で設定します。
