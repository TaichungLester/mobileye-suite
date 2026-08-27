# Mobileye Data Receiver

Android BLE receiver for the Waveshare ESP32-S3 Mobileye interpreter.

## Supported protocol

- Device name: `Mobileye-Interpreter`
- Service: `63000001-4d45-5945-4144-41534c4f4753`
- Command characteristic: `63000002-4d45-5945-4144-41534c4f4753`
- Notification characteristic: `63000003-4d45-5945-4144-41534c4f4753`
- Default application PIN: `630630`

The app supports `AUTH`, automatic `TIME` synchronization, persistent
`SET VEHICLE`, `INFO`, `LIST`, `GET`, `RAW`, `LIVE ON`, and `LIVE OFF`. It also
contains an on-screen AT35 V3.7a rule reference. Downloaded CSV and live AT35
sessions are stored below the app's external Documents directory in
`MobileyeReceiver`.

## Build

```text
gradlew.bat assembleDebug
```

APK: `app/build/outputs/apk/debug/app-debug.apk`
