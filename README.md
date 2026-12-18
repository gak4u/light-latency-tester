# light-latency-tester

Firmware and tooling for measuring the glass-to-glass latency of a video link, such as an
FPV camera and goggles, with a small microcontroller board and a light sensor module.

The board flashes its LED in front of the camera. A light sensor taped to the display detects
the flash when it appears on screen. The latency is the time between the two.

A worked example is in [`report/latency-test-report.pdf`](report/latency-test-report.pdf): a
100-trial test of the Tinker Glass analog mod.

## Hardware

| Part | Details |
|---|---|
| Board | Waveshare ESP32-S3-Zero (ESP32-S3FH4R2, 4 MB flash, native USB, no UART bridge) |
| Light source | The board's onboard WS2812 RGB LED, on GPIO21 |
| Sensor | LDR module with an LM393 comparator and a trim pot, powered from 3V3 |

### Wiring

| Sensor module pin | Board pin | Notes |
|---|---|---|
| VCC | 3V3 | |
| GND | GND | |
| DO | GPIO4 | Comparator output. HIGH in the dark, LOW when light is detected. |
| AO | GPIO1 (ADC1_CH0) | Optional. Many of these modules have no working analog output. |

Do not use GPIO0, 3, 45 or 46 (strapping pins) or GPIO19/20 (USB) for the sensor.

The module used for the example report has no usable AO, so the firmware ships with
`CFG_LDR_HAS_AO 0` and the digital trigger. If your module has a working AO, set
`CFG_LDR_HAS_AO 1` in [`include/config.h`](include/config.h). Use raw mode to check first.

The trim pot sets how much light counts as "detected". It strongly affects the result, so set
it once and leave it alone between calibration and measurement.

## Build and flash

The project uses [PlatformIO](https://platformio.org/) with the Arduino framework.

```sh
pio run -t upload
pio device monitor
```

PlatformIO has no board definition for the S3-Zero, so `platformio.ini` uses
`esp32-s3-devkitm-1` with the flash size overridden and USB CDC on boot enabled.

If the upload fails, hold the BOOT button while plugging in the USB cable, then upload again.

## Commands

The firmware takes single-character commands over USB serial at 115200 baud.

| Key | Action |
|---|---|
| `r` | Raw mode: stream `t_us,adc,do` at 1 kHz. Any key stops it. |
| `c` | Calibrate: 50 trials with the LED held against the sensor. Stores the median as the offset. |
| `m` | Measure: 100 trials through the camera and display. |
| `t` | Toggle the trigger source between analog (AO) and digital (DO). |
| `l` | Toggle the LED steady on, for aiming the camera. |
| `b` | Blink aid: reports how often the sensor sees light while the LED is on and off. |
| `s` | Print status: pins, trigger source and stored offsets. |

`tools/serial_cmd.py` sends a command and captures the output without resetting the board,
which is useful for scripting. It needs `pyserial`.

```sh
python tools/serial_cmd.py --port /dev/cu.usbmodemXXXX --send m --until "histogram" --duration 120 --out run.txt
```

## How to run a test

1. **Check the sensor.** Send `r`, then cover and uncover the sensor. DO should switch between
   1 and 0. If the ADC column also follows the light, your module has a working AO.
2. **Calibrate.** Hold the sensor directly against the LED and send `c`. The firmware accepts
   the result only when the 50 trials agree (standard deviation of 500 µs or less). The offset
   is stored in flash and subtracted from every later measurement.
3. **Set up the video link.** Point the camera at the LED. Tape the sensor to the display where
   the LED appears, and shield it from room light and from the LED itself.
4. **Check the light path.** Send `b`. The sensor should see light while the LED is on and
   none while it is off. Adjust the trim pot or the placement until it does.
5. **Run a control.** Cover the camera lens and send `m`. Every trial should be a miss. If any
   trial is detected, the sensor is seeing the LED directly and the result is not valid.
6. **Measure.** Uncover the lens and send `m`.

### What one trial does

1. Waits until the sensor has settled back to dark, for up to 3 s.
2. Samples the dark baseline for 20 ms.
3. Waits a random 300 to 700 ms, so flashes are not locked to the frame rate.
4. Turns the LED full white and records the time straight after the LED write returns.
5. Waits for the sensor to trigger. The digital trigger timestamps the edge in an interrupt.
6. Counts a miss if nothing is detected within 500 ms, then turns the LED off.

### Output

One CSV line per trial, then a summary and a text histogram:

```
# index,raw_us,corrected_ms,status
1,12741,12.69,ok
2,13857,13.81,ok
...
# count=100 misses=0 nosettle=0 early=0 of 100 trials
# min=9.27 median=12.74 mean=12.70 p95=15.22 max=16.23 sd=1.58
```

A trial status is `ok`, `miss` (no detection), `nosettle` (the sensor never returned to dark)
or `early` (the sensor triggered before the flash).

## Example result: Tinker Glass analog mod

The report covers a test of the Tinker Glass analog mod. The run in
[`report/data/`](report/data/) gave a median of 12.74 ms over 100 trials with no misses. The calibration offset was 51 µs and repeated to within about 15 µs.

The report explains how the spread of the readings relates to the frame interval and how to
convert the median into frames of latency.

To rebuild the report from the data:

```sh
uv run --with matplotlib --with reportlab report/make_report.py
```

The script loads Arial from the macOS system fonts folder. On another system, change
`FONT_DIR` in `report/make_report.py`.

## Limitations

- **An LDR is slow.** Its response time is roughly 10 to 50 ms and depends on brightness. The
  calibration measures the delay under the bare LED at full brightness. A display is dimmer,
  so the sensor responds more slowly there, and the measured latency is biased high. Treat
  the result as an upper limit.
- **The trim pot setting changes the result.** A less sensitive setting makes the sensor
  trigger later on the same flash.
- **The example run has no lens-covered control.** Step 5 above was not done for the example
  data, so that run does not rule out the sensor having seen the LED directly.
- A photodiode with a fast amplifier would remove the first two limits. The sensor sits behind
  a small interface so it can be swapped without changing the trial logic.

## Code layout

| Path | Contents |
|---|---|
| `include/config.h` | All pins, thresholds and trial counts |
| `src/main.cpp` | Serial commands, trial sequence and output |
| `src/sensor.h` | The `LightSensor` interface |
| `src/ldr_sensor.*` | The LDR module implementation |
| `src/stats.*` | Summary statistics and the histogram |
| `tools/serial_cmd.py` | Serial helper for scripted runs |
| `report/` | Tinker Glass analog mod test: data, the report generator and the PDF |

To use a different sensor, implement `LightSensor` and change the one line in `src/main.cpp`
that selects it.

## License

MIT. See [`LICENSE`](LICENSE).
