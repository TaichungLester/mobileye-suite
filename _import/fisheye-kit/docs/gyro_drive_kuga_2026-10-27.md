# Gyro on a moving Ford Kuga with CAN2 speed, 2026-10-27

esp32_vehicle 1.2.0. CAN2 on the Kuga speed message (0x202 bytes 6-7, 500 kbps), CAN1 on the JB CAN-A with an ME8 as
master (this board only listens, `tx1` stayed 0). LSM6DSO fixed in the car. No manual `Z`: the gyro was zeroed
automatically while the car stood. 300 s drive: standing, start-off, right/left/right/left turns at 2-27 km/h, stop.
Raw log `ME6/gyro_drive_kuga.log` (not in this repository).

## Results

| Check | Result |
|---|---|
| Automatic zeroing with the speed message | works: the calibration counter rose once per second while the car stood, `still` = 1 |
| Yaw while stopped (interior of the standing periods, 890 samples) | ours exactly 0.000 deg/s; ME8 within 0.2 deg/s |
| Start-off | yaw is live from the first status sample after the speed reaches 0.5 km/h (`still` 0) |
| Turn angle, ours / ME8 (turns above 70 deg) | -75.4 / -75.2, +102.1 / +102.8, -122.3 / -119.1, +130.5 / +128.4, +170.7 / +168.1 |

- The five large turns agree with the ME8 within 3 % (ratio 0.99-1.03), sign identical (left positive).
- Small turns (below 20 deg) differ by -8 to +33 %, which is within the noise of the ME8's 6 Hz 0x703 and of a few
  degrees of lane-position drift.
- The earlier standing test (2026-10-27, no speed message, `Z` zero) had shown ours 3-10 % lower than the ME8; with the
  speed-gated zeroing the scale matches. The difference is not fully explained (bias handling is the most likely cause).
- A first look at "yaw while stopped" showed up to 2.6 deg/s, but that was the 1 Hz speed poll lagging the speed changes:
  inside the standing periods the output is exactly 0.

## Not yet checked

- The CAN encoding of the gyro on a bus (0x703 / 0x760 bytes). The ME8 was master here, so this board did not transmit.
- The MOIS reacting to the turn rate (needs this board as master on the JB while driving).
- A RAC-700 (the speed message and the vibration of that vehicle).
