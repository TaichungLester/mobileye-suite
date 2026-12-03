package com.btreceiver.terminal.repository

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.content.Context
import android.location.LocationManager
import android.os.Build
import android.util.Log
import androidx.core.location.LocationManagerCompat
import com.btreceiver.terminal.R
import com.btreceiver.terminal.bluetooth.BluetoothBroadcastReceiver
import com.btreceiver.terminal.bluetooth.BluetoothConnectionManager
import com.btreceiver.terminal.bluetooth.BluetoothScanner
import com.btreceiver.terminal.model.BluetoothDeviceItem
import com.btreceiver.terminal.model.ConnectionState
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow

enum class BluetoothSupportState { NOT_SUPPORTED, DISABLED, ENABLED }

/**
 * Single source of truth for Bluetooth state. Wraps [BluetoothAdapter],
 * [BluetoothScanner], [BluetoothConnectionManager] and one long-lived
 * [BluetoothBroadcastReceiver] registered against the application context so
 * it survives Activity recreation (rotation) without double-registering.
 *
 * All public state is exposed as [StateFlow]/[SharedFlow] and is only ever
 * mutated on the main thread (repository methods are called from the
 * ViewModel on Dispatchers.Main, and the broadcast receiver's onReceive
 * also runs on the main thread since it is registered without a Handler).
 */
class BluetoothRepository(private val appContext: Context) {

    private val bluetoothManager =
        appContext.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager
    private val adapter: BluetoothAdapter? = bluetoothManager?.adapter

    private val scanner: BluetoothScanner? = adapter?.let { BluetoothScanner(it) }
    private val connectionManager = BluetoothConnectionManager()

    private val pairedDeviceMap = LinkedHashMap<String, BluetoothDeviceItem>()
    private val discoveredDeviceMap = LinkedHashMap<String, BluetoothDeviceItem>()

    private val _pairedDevices = MutableStateFlow<List<BluetoothDeviceItem>>(emptyList())
    val pairedDevices: StateFlow<List<BluetoothDeviceItem>> = _pairedDevices.asStateFlow()

    private val _discoveredDevices = MutableStateFlow<List<BluetoothDeviceItem>>(emptyList())
    val discoveredDevices: StateFlow<List<BluetoothDeviceItem>> = _discoveredDevices.asStateFlow()

    private val _isScanning = MutableStateFlow(false)
    val isScanning: StateFlow<Boolean> = _isScanning.asStateFlow()

    private val _bluetoothState = MutableStateFlow(currentSupportState())
    val bluetoothState: StateFlow<BluetoothSupportState> = _bluetoothState.asStateFlow()

    /** One-off user-facing messages (errors, pairing results) - not persisted UI state. */
    private val _events = MutableSharedFlow<String>(extraBufferCapacity = 16)
    val events: SharedFlow<String> = _events.asSharedFlow()

    val connectionState: StateFlow<ConnectionState> = connectionManager.connectionState
    val receivedBytes: SharedFlow<ByteArray> = connectionManager.receivedBytes

    private var receiverRegistered = false
    private val receiver = BluetoothBroadcastReceiver(
        onDeviceFound = ::handleDeviceFound,
        onBondStateChanged = ::handleBondStateChanged,
        onDiscoveryStarted = { _isScanning.value = true },
        onDiscoveryFinished = { _isScanning.value = false },
        onAdapterStateChanged = ::handleAdapterStateChanged,
    )

    val adapterOrNull: BluetoothAdapter? get() = adapter

    /** Call once when the owning ViewModel is created. Safe to call multiple times. */
    fun start() {
        if (receiverRegistered) return
        receiver.register(appContext)
        receiverRegistered = true
        Log.d(TAG, "start(): adapter=${adapter != null} enabled=${adapter?.isEnabled}")
        refreshPairedDevices()
    }

    fun refreshBluetoothState() {
        _bluetoothState.value = currentSupportState()
    }

    private fun currentSupportState(): BluetoothSupportState {
        if (adapter == null) return BluetoothSupportState.NOT_SUPPORTED
        return if (adapter.isEnabled) BluetoothSupportState.ENABLED else BluetoothSupportState.DISABLED
    }

    private fun handleAdapterStateChanged(state: Int) {
        refreshBluetoothState()
        when (state) {
            BluetoothAdapter.STATE_OFF, BluetoothAdapter.STATE_TURNING_OFF -> {
                _isScanning.value = false
                discoveredDeviceMap.clear()
                publishDiscovered()
                connectionManager.disconnect()
            }
            BluetoothAdapter.STATE_ON -> refreshPairedDevices()
        }
    }

    @SuppressLint("MissingPermission")
    fun refreshPairedDevices() {
        val scanner = scanner ?: return
        pairedDeviceMap.clear()
        scanner.pairedDevices().forEach { device ->
            val item = toDeviceItem(device, rssi = existingRssiFor(device.address))
            pairedDeviceMap[item.address] = item
            discoveredDeviceMap.remove(item.address)
        }
        publishPaired()
        publishDiscovered()
    }

    fun startScan(): Boolean {
        val scanner = scanner ?: run {
            Log.w(TAG, "startScan(): no BluetoothScanner (adapter is null)")
            return false
        }
        if (!isLocationEnabledIfRequired()) {
            Log.w(TAG, "startScan(): system Location is off, OS will not report discovery results")
            _events.tryEmit(appContext.getString(R.string.error_location_disabled))
            return false
        }
        discoveredDeviceMap.clear()
        publishDiscovered()
        val started = scanner.startDiscovery()
        Log.d(TAG, "startScan(): startDiscovery() = $started")
        if (!started) {
            _events.tryEmit(appContext.getString(R.string.error_scan_failed))
        }
        return started
    }

    /**
     * On API <= 30, classic Bluetooth discovery silently returns zero
     * results if the device's system-wide Location toggle is off - even
     * though this app never reads GPS and only needs it because the OS
     * ties discovery to that setting on these versions. On API 31+ this is
     * not required (BLUETOOTH_SCAN is declared with neverForLocation).
     */
    private fun isLocationEnabledIfRequired(): Boolean {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) return true
        val locationManager =
            appContext.getSystemService(Context.LOCATION_SERVICE) as? LocationManager
                ?: return true
        return LocationManagerCompat.isLocationEnabled(locationManager)
    }

    fun stopScan() {
        scanner?.stopDiscovery()
    }

    @SuppressLint("MissingPermission")
    fun pairDevice(item: BluetoothDeviceItem) {
        try {
            val started = item.device.createBond()
            if (!started) {
                _events.tryEmit(appContext.getString(R.string.error_pair_failed, item.name))
            }
        } catch (e: SecurityException) {
            _events.tryEmit(appContext.getString(R.string.error_missing_permission))
        }
    }

    /**
     * [BluetoothDevice.removeBond] is not part of the public SDK (it exists
     * on the platform but has no public accessor), so this calls it via
     * reflection - the only way for a normal app to unpair without sending
     * the user to system Bluetooth settings. If the platform ever blocks
     * this method, this fails closed (returns false) and the caller falls
     * back to telling the user to unpair from system settings instead.
     */
    @SuppressLint("MissingPermission")
    fun unpairDevice(item: BluetoothDeviceItem) {
        val removed = try {
            item.device.javaClass.getMethod("removeBond").invoke(item.device) as? Boolean ?: false
        } catch (e: Exception) {
            false
        }
        if (removed) {
            _events.tryEmit(appContext.getString(R.string.event_unpair_succeeded, item.name))
        } else {
            _events.tryEmit(appContext.getString(R.string.error_unpair_failed))
        }
    }

    fun connect(item: BluetoothDeviceItem) {
        if (!item.isPaired) {
            _events.tryEmit(appContext.getString(R.string.error_not_paired))
            return
        }
        scanner?.stopDiscovery()
        connectionManager.connect(item.device, item.name)
    }

    fun disconnect() {
        connectionManager.disconnect()
    }

    @SuppressLint("MissingPermission")
    private fun handleDeviceFound(device: BluetoothDevice, rssi: Int?) {
        val item = toDeviceItem(device, rssi = rssi ?: existingRssiFor(device.address))
        Log.d(TAG, "handleDeviceFound: name=${item.name} address=${item.address} bondState=${item.bondState} rssi=$rssi")
        if (item.isPaired) {
            pairedDeviceMap[item.address] = item
            discoveredDeviceMap.remove(item.address)
            publishPaired()
        } else {
            discoveredDeviceMap[item.address] = item
        }
        publishDiscovered()
    }

    private fun handleBondStateChanged(device: BluetoothDevice, bondState: Int) {
        val previousState = pairedDeviceMap[device.address]?.bondState
            ?: discoveredDeviceMap[device.address]?.bondState
        val item = toDeviceItem(device, bondState, rssi = existingRssiFor(device.address))
        when (bondState) {
            BluetoothDevice.BOND_BONDED -> {
                pairedDeviceMap[item.address] = item
                discoveredDeviceMap.remove(item.address)
                _events.tryEmit(appContext.getString(R.string.event_pair_succeeded, item.name))
            }
            BluetoothDevice.BOND_NONE -> {
                pairedDeviceMap.remove(item.address)
                discoveredDeviceMap[item.address] = item
                if (previousState == BluetoothDevice.BOND_BONDING) {
                    _events.tryEmit(appContext.getString(R.string.error_pair_failed, item.name))
                }
            }
            BluetoothDevice.BOND_BONDING -> {
                discoveredDeviceMap[item.address] = item
            }
        }
        publishPaired()
        publishDiscovered()
    }

    @SuppressLint("MissingPermission")
    private fun toDeviceItem(
        device: BluetoothDevice,
        bondStateOverride: Int? = null,
        rssi: Int? = null,
    ): BluetoothDeviceItem {
        val name = try {
            device.name
        } catch (e: SecurityException) {
            null
        } ?: appContext.getString(R.string.unknown_device_name)
        val bondState = bondStateOverride ?: try {
            device.bondState
        } catch (e: SecurityException) {
            BluetoothDevice.BOND_NONE
        }
        return BluetoothDeviceItem(device, name, device.address, bondState, rssi)
    }

    /** Carries a previously-seen RSSI forward across updates that don't themselves carry a fresh one. */
    private fun existingRssiFor(address: String): Int? =
        pairedDeviceMap[address]?.rssi ?: discoveredDeviceMap[address]?.rssi

    private fun publishPaired() {
        _pairedDevices.value = pairedDeviceMap.values.sortedBy { it.name }
    }

    private fun publishDiscovered() {
        _discoveredDevices.value = discoveredDeviceMap.values.toList()
    }

    /** Call once, when the owning ViewModel is truly finished (onCleared). */
    fun release() {
        scanner?.stopDiscovery()
        connectionManager.release()
        if (receiverRegistered) {
            receiver.unregister(appContext)
            receiverRegistered = false
        }
    }

    companion object {
        private const val TAG = "BTReceiver"
    }
}
