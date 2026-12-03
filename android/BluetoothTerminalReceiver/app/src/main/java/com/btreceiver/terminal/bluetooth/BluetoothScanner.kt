package com.btreceiver.terminal.bluetooth

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.util.Log

/**
 * Thin wrapper around [BluetoothAdapter] discovery + bonded-device lookup.
 * Callers are responsible for checking BLUETOOTH_SCAN / BLUETOOTH_CONNECT
 * (via [com.btreceiver.terminal.utils.PermissionUtils]) before invoking these
 * methods; the calls are suppressed here rather than re-checked, to keep a
 * single source of truth for the permission gate.
 */
class BluetoothScanner(private val adapter: BluetoothAdapter) {

    val isDiscovering: Boolean
        @SuppressLint("MissingPermission")
        get() = adapter.isDiscovering

    @SuppressLint("MissingPermission")
    fun pairedDevices(): Set<BluetoothDevice> {
        return try {
            adapter.bondedDevices ?: emptySet()
        } catch (e: SecurityException) {
            emptySet()
        }
    }

    @SuppressLint("MissingPermission")
    fun startDiscovery(): Boolean {
        return try {
            if (adapter.isDiscovering) {
                adapter.cancelDiscovery()
            }
            val started = adapter.startDiscovery()
            Log.d(TAG, "adapter.startDiscovery() returned $started")
            started
        } catch (e: SecurityException) {
            Log.e(TAG, "startDiscovery() SecurityException", e)
            false
        }
    }

    @SuppressLint("MissingPermission")
    fun stopDiscovery() {
        try {
            if (adapter.isDiscovering) {
                adapter.cancelDiscovery()
            }
        } catch (e: SecurityException) {
            // No-op: nothing to cancel if permission was revoked mid-scan.
        }
    }

    companion object {
        private const val TAG = "BTReceiver"
    }
}
