package com.btreceiver.terminal.model

import android.bluetooth.BluetoothDevice

/**
 * UI-facing snapshot of a [BluetoothDevice]. The name is resolved eagerly
 * (at scan/query time, while BLUETOOTH_CONNECT is known to be granted)
 * because [BluetoothDevice.getName] can throw [SecurityException] on API 31+
 * if the permission is revoked later, and because it may legitimately return
 * null for devices that haven't broadcast a name yet.
 */
data class BluetoothDeviceItem(
    val device: BluetoothDevice,
    val name: String,
    val address: String,
    val bondState: Int,
    /**
     * Signal strength in dBm from the most recent ACTION_FOUND seen for this
     * device. Classic Bluetooth has no API to read RSSI on demand outside of
     * discovery, so this is only known/updated while a scan is running (or
     * has run before) and is null otherwise - not necessarily "unknown
     * forever", just "not scanned yet".
     */
    val rssi: Int? = null,
) {
    val isPaired: Boolean
        get() = bondState == BluetoothDevice.BOND_BONDED

    val isBonding: Boolean
        get() = bondState == BluetoothDevice.BOND_BONDING
}
