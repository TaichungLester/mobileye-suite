# Bench acceptance test

1. Confirm 7-36 V input polarity, CAN H/L polarity and exactly two 120 ohm bus
   terminations. With power off, CAN H-to-L should normally measure about 60 ohm.
2. Set vehicle number and RTC through BLE, reboot, then verify `INFO`.
3. Replay representative `0x700`, `0x760`, `0x610`, `0x620`, `0x630` frames at
   500 kbit/s and 66-100 ms periods.
4. Verify every AT35 activation appears once on RS485/RS232 and each sustained
   activation later gets a COMPLETE CSV row with start and end time.
5. Verify GPIO1 is near 3.3 V at idle and near 0 V for both 0x630 Byte5 bit2
   (Peds FCW) and bit3 (Peds in DZ).
6. Remove power during log writes at least 100 times, remount and verify existing
   CSV files remain readable.
7. Fill the log partition at the expected worst-case event rate and confirm at
   least 14 complete calendar days remain.
8. Interrupt and resume BLE `GET` transfers at several offsets; compare the
   reconstructed file byte-for-byte with the UART/USB debug copy.
