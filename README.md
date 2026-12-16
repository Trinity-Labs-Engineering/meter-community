# meter

[Contributing](CONTRIBUTING.md) · [Software licence and exceptions](COPYING/COMMUNITY.md)

Passive JUCE/JACK post-amp meter service for Houston.

It exposes:

- fixed JACK stereo input ports for `post_in_l` and `post_in_r`
- transparent stereo output ports for `post_out_l` and `post_out_r`
- a localhost JSON API at `/health`, `/state`, `/ports`, and `POST /api`
- passive peak/RMS/clipping metering without owning or replacing the signal path
- a native binary named `houston_meter_service`

## Build

Initialize native dependencies and fetch JUCE/cpp-httplib:

```bash
./init.sh
```

Native build:

```bash
./build.sh
```

## Run

```bash
build/bin/houston_meter_service --port 7712 --jack-name houston_meter
```

Useful flags:

```bash
build/bin/houston_meter_service --autostart-jack --allow-renamed-client
build/bin/service --port 7712
```

Run two transparent meter stages for a pre/post Guitarix setup:

```bash
./test.sh
```

The script starts `houston_meter_pre` and `houston_meter_post`. Connect each
instance's inputs and outputs in QjackCtl; each instance copies its inputs to
the corresponding outputs while measuring them. It also starts the separate
`meter_monitor.py` terminal display; press Ctrl-C to stop everything.

Both the Houston UI and terminal monitor display peak headroom through +12 dB.

## ARM64

ARM64 cross-build for Raspberry Pi:

```bash
./scripts/sync-pi-sysroot.sh artemis@raspberrypi.local
./scripts/build-aarch64.sh
```

### Display polling

`GET /levels` returns only `meter.available`, `peak_l`, `peak_r`, `rms_l`,
`rms_r`, `clipped_l`, and `clipped_r`. These read atomic state; input connection
availability is updated by JACK's graph-order callback. Use this endpoint for
live UI meters. `/state` retains the complete diagnostic snapshot, including
JACK connection enumeration, and should not be polled at display frequency.

After updating the meter source, rebuild and restart both pre/post meter services.
Houston uses `/levels` at up to 10 Hz, pauses while hidden, and backs off on
failure. With an older service that returns 404 for `/levels`, it falls back to
`/state` at 1 Hz until the meter view is reopened.

## Licence and acknowledgements

[Licence, credits and third-party terms](COPYING/README.md)
