# LSM6DSO gyro bench test, 2026-10-26

Firmware `esp32_vehicle` 1.1.5 (the `Y 1` USB stream prints `y <ms> <yaw> <roll> <pitch> <cal> <upx> <upy> <upz>`
every 74 ms, deg/s, left turn positive). Board: Waveshare ESP32-S3-CAN-2CH with the YRTEK LSM6DSO module on the SH1.0
port. No CAN bus connected for this test (the CAN output was not exercised).

## Findings that shaped the firmware

- The I2C scan finds the sensor at **0x6A, WHO_AM_I 0x6C, SDA = IO2, SCL = IO1** (the opposite of the pin labels).
  The firmware tries both orders.
- Init failed at first for two reasons: a failed repeated-start read (probing the wrong SDA/SCL order) left the
  arduino-esp32 I2C driver locked, and the module is only reliable at 100 kHz. Fixed in 1.1.3 / 1.1.4 with stop-then-read
  transactions, a 9-clock bus clear after every pin change, 3 retries per step and a register read-back after setup.
- Hand-held tests never update the orientation: the stillness rule needs gyro sd < 0.5 deg/s over 1 s when no vehicle
  data is present (2 deg/s with the vehicle at speed 0). Put the board on a table when changing its orientation.

## Results

| Test | Result |
|---|---|
| Standstill, flat | yaw within +-0.04 deg/s, gyro bias about 0.3 deg/s removed automatically |
| Flat, left turn about 90 deg | +86.4 deg, peak +139 deg/s |
| Flat, left turn about 90 deg (second run) | +91.5 deg, peak +189 deg/s |
| Upside down on a table | up vector (0.05, 0.02, -1.0), re-zeroed every second, yaw about 0.01 deg/s |
| Upside down, left turn about 90 deg | **+95.6 deg**, same sign as flat |
| Upside down, return from a right turn | +86.8 deg |

So the sign (left positive), the scale (8.75 mdps/LSB) and the automatic orientation work in both orientations.

## Not verified yet

- The CAN encoding of the gyro (0x703 bytes 1-6 = -dps/0.00875, 0x760 byte1 0xEF, bytes 5-6 = +dps/0.00875, as
  measured on the ME8) has not been captured on a bus. Check it with a GCAN on CAN1 (ACK needed) or with the JB.
- Comparison against a real ME8 on the same vehicle during turns.
- Behaviour on a moving vehicle (bias re-zero only at speed 0, vibration level while standing with the engine running).
