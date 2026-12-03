# ME8 0x703 roll and pitch: what the bytes mean, 2026-10-27

Question: do bytes 3-6 of the ME8 gyro message 0x703 carry real roll and pitch rates, and which way is positive?

## What the protocol documents say

- **ME8 CAN Standard Output Protocol v1.3, section 8 (0x703)**: byte 0 bit 7 = gyro available, bytes 1-2 yaw rate, bytes 3-4 roll rate,
  bytes 5-6 pitch rate. Each is a signed 16-bit value, MSB first, deg/s, range -180..+180, conversion raw x (-0.00875).
  Period about 110 ms. **No axis definition and no positive direction is given for any of the three.**
- **ME6 Standard CAN Output Protocol Rev 2.7, section 6 (0x703)**: only bytes 1-2 are defined ("X Axis Data", invalid value 0x8000).
  Bytes 3-6 are **reserved**. So roll and pitch exist only on the ME8.
- The ME5 and Shield+ status documents have nothing on 0x703 axes.
- **ME8 protocol V0.6 (Sept 2021) and V0.9 (Mobileye8 connect, "old" folder)**: section 8 is word for word the same as v1.3
  (same byte layout, deg/s, +-180, raw x (-0.00875), about 110 ms, no axis or sign definition, no invalid value). Differences:
  - V0.6 overview table lists "IMS KeepAlive 0x703" next to the Gyro 0x720-0x726 row. Looks like a table error, the detail section and
    our measurements show 0x703 is the gyro message. V0.9 lists it as "Gyro 0x703".
  - In both versions the 0x760 "Gyro Value" (byte 5-6) is described as a signed yaw rate "scaled up by dividing by -0.00875", i.e. only yaw,
    which matches the measured 0x760 byte 5-6 = -(0x703 yaw raw).
  - The byte table of 0x760 in these documents ends at the Gyro value; bytes 3-4 are not described (the "G_Data" signal exists only in
    the CarInfo.dbc of the same package).

## Measurement (me8_pitch_overpass.log, not in this repository)

Setup: ME8 (master, on the windscreen, mounted tilted because the windscreen is raked) + JB + MOIS on CAN-A, our board with the
LSM6DSO listening only (`W 1`, `L 1`, `Y 1`, one USB serial port). 245 s drive, speed up to 52 km/h, one ramp up and one ramp down with
uneven speed. The sensor sat flat on the back seat, connector edge toward the front, component side up.
ME8 0x703: 2208 frames. Our `Y 1` stream: 3311 lines (yaw, roll, pitch in deg/s, our roll/pitch are two arbitrary horizontal axes).

| Result | Value |
|---|---|
| ME8 byte0 | 0x84 in all 2208 frames (0x88 in the 2026-10-16 drive): GPS status, see "byte0" below |
| ME8 yaw range / sd | -22.7 .. +6.4 deg/s / 2.6 |
| ME8 roll range / sd | -10.0 .. +8.4 deg/s / 1.0 |
| ME8 pitch range / sd | -9.1 .. +14.4 deg/s / 1.3 |

**Roll and pitch are real measurements.** Our independent gyro follows them in time (lag about -20 ms):

| ME8 channel | best matching channel of ours | correlation |
|---|---|---|
| yaw | yaw | 1.00 |
| roll | our "pitch" (rotation about the sensor -X axis) | 0.86 |
| pitch | our "roll" (rotation about the sensor +Y axis) | 0.94 |

Least squares fit, ME8 channel = sum of our three channels (rows: ours yaw, roll, pitch; columns: ME8 yaw, roll, pitch):

```
            ME8 yaw  ME8 roll  ME8 pitch
our yaw      0.97    -0.09     -0.02
our roll     0.01     0.04      1.03
our pitch    0.10     0.97     -0.05
```

- An almost pure permutation with gains 0.97 to 1.03: **no scale difference and no sign inversion**.
- The cross terms are 0.1 or less (about 6 degrees, can be our own sensor alignment). If the ME8 reported its raw sensor axes, tilted by the
  windscreen rake (30 degrees or more on a small vehicle), the cross terms would be about 0.5. They are not, so **the ME8 output is already
  in vehicle axes** (it compensates its mounting angle).

## byte0 (from the ME8 Gyro.dbc, "Mobileye8 connect/document/All protocols/Gyro.dbc")

The DBC (message 1795 = 0x703, 7 bytes) defines byte0 completely and the other signals match the measurement (Yaw_Data bytes 1-2,
Roll_Data bytes 3-4, Pitch_Data bytes 5-6, big-endian signed, factor -0.00875 deg/s; no axis or sign definition in the DBC either):

| Bits | Signal | Values |
|---|---|---|
| 7 | Gyro_sensor_Data_Available | 0 disabled, 1 enabled |
| 3:2 | GPS_Status | 0 GPS Off, 1 GPS On, 2 GPS not available, 3 GPS not valid |
| 1:0 | GSM_status | 0 GSM Off, 1 GSM On, 2 GSM not available, 3 GSM not valid |

So the earlier unknown bits 2 and 3 are the **ME8 GPS status** (the ME8 Connect has a GPS and a GSM modem), not anything about the gyro:

| byte0 | Meaning | Seen |
|---|---|---|
| 0x80 | gyro, GPS Off, GSM Off | ME6 (ME6MOIS.log, always), ME8 at some moments; **what our board sends** |
| 0x84 | gyro, GPS On | ME8, outdoors drives (me8_pitch_overpass.log, all 2208 frames) |
| 0x86 | gyro, GPS On, GSM not available | ME8, one frame |
| 0x88 | gyro, GPS not available | ME8 after power-up and indoors (me8_gyro_rotation.log of 2026-10-16, all frames) |

Typical ME8 sequence after power-up (gyro_vs_me8.log): 0x88 (t=0), 0x80 (t=42 s), 0x84 (t=83 s), 0x86 (t=146 s), i.e. the GPS
status moves while the unit acquires a fix. MOIS accepts our constant 0x80, so nothing has to be changed in the firmware.

## Axis directions

Sensor axes found with a tilt test: board resting on a table, connector edge raised about 40 degrees, `Z` to re-learn the gravity vector,
`up` = (+0.64, 0.03, 0.77). The connector edge is the front of the vehicle in the drive, so sensor +X = front, +Z = up, +Y = left
(right-handed). Yaw positive = left turn (measured on 2026-10-16 and again here).

With the raw x (-0.00875) conversion, positive values mean:

| 0x703 bytes | Name | Axis | Positive direction |
|---|---|---|---|
| 1-2 | yaw rate | vertical | left turn (counter-clockwise from above) |
| 3-4 | roll rate | vehicle front-back axis | **left side down** (rotation about the backward axis) |
| 5-6 | pitch rate | vehicle left-right axis | **nose down** (so the start of an uphill gives a negative value) |

Evidence level: the channel assignment and the gains come from the fit above (strong). The signs come from the sensor axes plus the
right-hand rule plus the positive fit gains, **not from a directly observed physical event**: the overpass drive had no clean ramp transition
(mean pitch rate only 0.3 to 0.5 deg/s, buried in road roughness of +-1..2 deg/s at 6 Hz). A direct check would be a steep short ramp at about
10 km/h (underground car park, 10 to 15 percent grade, expected peak above 5 deg/s) or the nose dip when braking.

## What our firmware sends (esp32_vehicle 1.2.0, unchanged)

- Yaw is exact whatever the mounting orientation (gravity vector + gyro).
- Roll (bytes 3-4) and pitch (bytes 5-6) are rotations about **two arbitrary horizontal sensor axes** chosen from the gravity vector, **not**
  the vehicle axes. With the sensor mounted flat and +X to the front they come out as: bytes 3-4 = rotation about the sensor Y axis (the
  ME8's pitch), bytes 5-6 = rotation about -X (the ME8's roll), i.e. **swapped compared to the ME8**.
- Decision: the firmware is **not changed**. Aligning them needs a fixed mounting direction (or a start-up forward calibration), and the
  mounting direction in the vehicles will not be the same. Roll and pitch are valid rates but their physical meaning follows the mounting
  direction. This has no effect on yaw, which is what the MOIS echo (0x663) shows it uses; whether MOIS or BSIS use roll or pitch at all is
  not known.
- When the vehicle speed is known and below 0.5 km/h all three are sent as 0, like the ME8.

## Open

- Direct physical check of the roll and pitch signs (ramp or braking test).
- Whether MOIS or BSIS use roll or pitch (test: send them as constant 0 and compare the side-display alerts).
