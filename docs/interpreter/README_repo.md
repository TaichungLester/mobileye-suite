> Moved from the root of the former `mobileye-interpreter` repository. Paths below refer to the mobileye-suite layout.

# Mobileye Interpreter

Latest prepared Wi-Fi firmware: **0.5.2**, ESP-IDF 5.3.1, Waveshare ESP32-S3-RS485-CAN. Not yet deployed to the bus; last confirmed device version is 0.5.1.
Signed remote OTA from 0.5.0 to 0.5.1 was verified on 2026-10-14 using a Douli response and Cubi HTTPS download.

Current documents: [firmware guide](../../firmware/interpreter-wifi/README.md),
[API specification](../../firmware/interpreter-wifi/API_SPEC.md),
[Douli JSON guide 0.5.2](../../firmware/interpreter-wifi/斗立_JSON與警報格式_0.5.2.md).
The guide includes Chinese code descriptions and Douli firmware-hosting requirements. JSON is unchanged from 0.5.1.
0.5.2 starts in station mode, uses a locally provisioned factory Wi-Fi when no SSID is saved, and opens setup AP only after BOOT is held for about 3 seconds. Existing saved Wi-Fi is preserved. Real factory credentials and prebuilt images containing them are not published here.
The BLE/Android project below is separate and retained for history; its storage and protocol rules do not apply to the Wi-Fi firmware.

## Separate BLE implementation

- Receives Mobileye CAN data at 500 kbit/s.
- Decodes the configured AT35 V1 / V3.7a warning rules.
- Includes B1-B6 camera annotations:
  - B1/B2: left camera.
  - B3/B4: right camera.
  - B5/B6: front MOIS camera.
- Outputs AT35 data over RS232 on GPIO2 at 9600 8N1.
- Provides a 630 warning output on GPIO1 (idle 3.3 V, active 0 V).
- Stores warning events for 180 days in daily CSV files.
- Uses filenames in the form `<vehicle>_YYYYMMDD.csv`.
- Records vehicle ID, event, start/end date and time, duration, speed, and note.
- Supports BLE file listing, resumable reads, raw CAN snapshots, and live AT35 data.
- Uses the onboard PCF85063 RTC and supports time synchronization from the app.

## Repository layout

- `firmware/interpreter-wifi`: Wi-Fi/HTTPS interpreter 0.5.2; compact adas.v2 unchanged from 0.5.1, no count/ongoing fields, Mobileye error code and Wi-Fi heartbeat information, protected LAN management, local web OTA and signed remote OTA. Live-only single-attempt delivery, 1024 PSRAM records/site.
- `server`: Cubi receiver 0.2.1-ota-host with optional public firmware download route. Its event validator retains the earlier v2 format and is NOT yet compatible with all 0.5.1 compact events. Firmware hosting works independently of ingestion.
- `firmware/interpreter-ble`: current ESP-IDF firmware.
- `android/MobileyeDataReceiver`: current Android BLE receiver.
- `docs/interpreter/Mobileye_Interpreter_使用說明.md`: installation and operating guide.
- `archive/interpreter-prototype`: original firmware prototype retained for history.
- `tools/interpreter_tester`: original host-side test tools.

Vendor Mobileye manuals, AT35 source spreadsheets, vehicle data, build caches,
local SDK paths, and credentials are intentionally not included.

## Wi-Fi deployment

The Wi-Fi project is separate from the existing BLE/Android implementation. See
[Wi-Fi documentation](../../firmware/interpreter-wifi/README.md) and
[Cubi receiver documentation](../../server/README.md).

Current deployment uses exactly two ADAS destinations: CSBus
`https://www.csbus.com.tw/Api_Adas_ScheTime.aspx` and Douli
`https://www.matificial.com/Api_Adas_ScheTime.aspx`.
Cubi `https://lestercubi.tailbd3f34.ts.net/` provides the tested firmware download; it is not a third ADAS destination. Only configured Matificial replies can trigger remote OTA.
Never commit the actual Cubi key, Wi-Fi credentials, receiver data directory,
or device Flash dumps. This repository update does not change device settings.

## Firmware build

Install ESP-IDF 5.5.5, open an ESP-IDF PowerShell, and run:

```powershell
Set-Location .\firmware\esp32s3
idf.py set-target esp32s3
idf.py build
idf.py -p COM14 flash
```

The custom partition table contains a factory application, two OTA slots, and
an approximately 9.88 MiB FAT event-log partition.

## Android build

Open `android/MobileyeDataReceiver` in Android Studio, or run:

```powershell
Set-Location .\android\MobileyeDataReceiver
.\gradlew.bat assembleDebug
```

Prebuilt firmware and APK packages are published under GitHub Releases.

## Security

The development default BLE application PIN is `630630`. Change this and use
a unique credential per device before production or fleet deployment. Secure
Boot, flash/NVS encryption, signed OTA, and per-device provisioning are also
recommended for production.

## Safety

Validate CAN wiring, termination, voltage levels, isolated interfaces, event
rules, RTC backup, and output behavior on a bench before installation in a
vehicle. This project is an interpreter/logger and must not be used to control
safety-critical vehicle functions.

## License

No open-source license has been granted. The source is publicly visible, but
all rights remain reserved unless a license is added later.
