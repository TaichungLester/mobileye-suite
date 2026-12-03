# ME6 (Shield+) gyro during a left turn, 2026-10-31

Question: do the Shield+ ME6 left-turn recordings tell which 0x703 bytes are the yaw and which way is positive, and does
anything in our firmware or settings need to change?

Sources (not in this repository), `Mobileye6/Integration/Simulator_EyeCAN/`:

- `shield L PCW_org.txt`: 12.3 s, ME6 + left side unit, left-side pedestrian collision warning during a left turn.
- `shield_L_Ped_DZ_org.txt`: 11.4 s, same system, left-side pedestrian in the danger zone during a left turn.
- Reference at standstill: `ME6/ME6MOIS.log` (another ME6, vehicle stopped).
- Axis names from `Mobileye6/Integration/Mobileye_CAN_Output_Logs_&_DBC/gyro.dbc`: 0x703 byte0 = data available,
  bytes 1-2 X, 3-4 Y, 5-6 Z, each signed 16-bit big-endian, x(-0.00875) deg/s.

## Result

Vehicle speed 4-6 km/h in both files, steady turn rate for the whole recording (deg/s, after x -0.00875):

| 0x703 bytes | DBC name | Left turn, both files | ME6 at standstill |
|---|---|---|---|
| 1-2 | X | **+3.8** (sd 0.6 / 1.0) | -0.8 |
| 3-4 | Y | about 0 | about 0 |
| 5-6 | Z | **+2.4** (sd 0.4 / 0.7) | +0.1 |

- **Left turn = positive** on bytes 1-2, the same sign as the ME8 (2026-10-16).
- The turn rate is split over X and Z, Y does not move: the ME6 reports its **raw sensor axes**, tilted with the
  windscreen by about atan(2.4 / 3.8) = 33 deg. Combined rate 4.5 deg/s, i.e. a radius of about 14 m at 4 km/h, a normal
  slow left turn.
- This is exactly the cross term (about 0.5) predicted in `me8_roll_pitch_2026-10-27.md` for a gyro that does not
  compensate its mounting. The ME8 showed cross terms of 0.1 or less, so **the ME8 compensates its mounting and the ME6
  does not**.
- The ME6 bytes 1-2 also carry a standstill bias (-0.8 deg/s on the reference unit); the ME8 outputs a bias-free rate.

## The ME6 never sent yaw in 0x760

In both recordings 0x760 byte1 = 0xAF (gyro-available bit clear) and bytes 5-6 = 0 during the turn, and the side unit's
echo (0x661 / 0x761 bytes 5-6) stayed 0. The left side unit still raised PCW and danger-zone warnings in the turn.
So a Shield+ side unit gives warnings in a turn **without** a yaw rate from 0x760; with the ME8 it receives one
(0xEF + bytes 5-6) and echoes it. Whether it then uses 0x703 instead, or no yaw at all, is not visible on the bus.

## Settings review

| Item | Current behaviour | Change? |
|---|---|---|
| `esp32_vehicle` with LSM6DSO | ME8 style: yaw in vehicle axes, bias re-zeroed at standstill, 0x703 bytes 1-2 = -yaw/0.00875, 0x760 0xEF + bytes 5-6 | **No.** We replace an ME8, the ME8 format is the target, and the sign agrees with this ME6 data |
| `esp32_vehicle` without IMU | replays the recorded ME6 sequence, 0x760 0xAF | **No.** This is the ME6 behaviour, under which the side units warned in turns |
| Splitting yaw over X and Z like the ME6 | not done | **No.** That is an ME6 artefact; the ME8 sends compensated axes |
| `esp32_kit` turn buttons | sent the yaw only in 0x703 bytes 1-2, 0x760 stayed 0xAF / 0 | **Yes, changed:** a turn now also sends 0x760 byte1 0xEF and bytes 5-6 = +yaw/0.00875 like the ME8, because the MOIS reads the turn rate from 0x760. Sign unchanged (left positive), the invert button stays off. Needs to be flashed onto the kit board |
| Kit replay sequence (recorded ME6, -0.8 deg/s bias on bytes 1-2) | used when no turn is active | No. Below 0.1 deg/s of curvature effect above walking speed; same as a real ME6 |

## Open

- No right-turn ME6 recording: right = negative is inferred, not measured on the ME6 (it is measured on the ME8).
- 0x760 byte0 is 0 in both ME6 files, so the vehicle blinkers were not wired there and cannot confirm the turn direction;
  the direction comes from the file names (left-side warnings, "L").
