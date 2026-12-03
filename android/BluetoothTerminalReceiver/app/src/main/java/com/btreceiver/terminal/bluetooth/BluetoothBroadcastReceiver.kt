package com.btreceiver.terminal.bluetooth

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import android.util.Log

/**
 * Bridges Bluetooth system broadcasts to plain callbacks so the rest of the
 * app never touches [Intent] directly. A single instance is registered once
 * by the repository (against the application context) and unregistered
 * exactly once on release, guarded so a duplicate register/unregister call
 * never crashes the app.
 */
class BluetoothBroadcastReceiver(
    private val onDeviceFound: (BluetoothDevice, Int?) -> Unit,
    private val onBondStateChanged: (BluetoothDevice, Int) -> Unit,
    private val onDiscoveryStarted: () -> Unit,
    private val onDiscoveryFinished: () -> Unit,
    private val onAdapterStateChanged: (Int) -> Unit,
) : BroadcastReceiver() {

    private var registered = false

    fun register(context: Context) {
        if (registered) return
        val filter = IntentFilter().apply {
            addAction(BluetoothDevice.ACTION_FOUND)
            addAction(BluetoothDevice.ACTION_BOND_STATE_CHANGED)
            addAction(BluetoothAdapter.ACTION_DISCOVERY_STARTED)
            addAction(BluetoothAdapter.ACTION_DISCOVERY_FINISHED)
            addAction(BluetoothAdapter.ACTION_STATE_CHANGED)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            // These are read-only system broadcasts (discovery/found/bond state);
            // RECEIVER_NOT_EXPORTED was observed to silently never deliver them on
            // at least one Android 16 / One UI device, so this registers exported.
            context.registerReceiver(this, filter, Context.RECEIVER_EXPORTED)
        } else {
            @Suppress("UnspecifiedRegisterReceiverFlag")
            context.registerReceiver(this, filter)
        }
        registered = true
    }

    fun unregister(context: Context) {
        if (!registered) return
        try {
            context.unregisterReceiver(this)
        } catch (e: IllegalArgumentException) {
            // Already unregistered (e.g. race on rapid destroy) - safe to ignore.
        } finally {
            registered = false
        }
    }

    @SuppressLint("MissingPermission")
    override fun onReceive(context: Context, intent: Intent) {
        when (intent.action) {
            BluetoothDevice.ACTION_FOUND -> {
                val device = getDeviceExtra(intent) ?: return
                val rawRssi = intent.getShortExtra(BluetoothDevice.EXTRA_RSSI, Short.MIN_VALUE)
                val rssi = if (rawRssi == Short.MIN_VALUE) null else rawRssi.toInt()
                Log.d(TAG, "ACTION_FOUND: address=${device.address} rssi=$rssi")
                onDeviceFound(device, rssi)
            }

            BluetoothDevice.ACTION_BOND_STATE_CHANGED -> {
                val device = getDeviceExtra(intent) ?: return
                val bondState = intent.getIntExtra(
                    BluetoothDevice.EXTRA_BOND_STATE,
                    BluetoothDevice.BOND_NONE
                )
                Log.d(TAG, "ACTION_BOND_STATE_CHANGED: address=${device.address} bondState=$bondState")
                onBondStateChanged(device, bondState)
            }

            BluetoothAdapter.ACTION_DISCOVERY_STARTED -> {
                Log.d(TAG, "ACTION_DISCOVERY_STARTED")
                onDiscoveryStarted()
            }

            BluetoothAdapter.ACTION_DISCOVERY_FINISHED -> {
                Log.d(TAG, "ACTION_DISCOVERY_FINISHED")
                onDiscoveryFinished()
            }

            BluetoothAdapter.ACTION_STATE_CHANGED -> {
                val state = intent.getIntExtra(BluetoothAdapter.EXTRA_STATE, BluetoothAdapter.ERROR)
                Log.d(TAG, "ACTION_STATE_CHANGED: state=$state")
                onAdapterStateChanged(state)
            }
        }
    }

    private fun getDeviceExtra(intent: Intent): BluetoothDevice? {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            intent.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE, BluetoothDevice::class.java)
        } else {
            @Suppress("DEPRECATION")
            intent.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE)
        }
    }

    companion object {
        private const val TAG = "BTReceiver"
    }
}
