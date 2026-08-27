package com.adasmobile.mobileyereceiver

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.ParcelUuid
import java.util.UUID

@SuppressLint("MissingPermission")
class MobileyeBleClient(
    context: Context,
    private val listener: Listener,
) {
    data class DeviceItem(val device: BluetoothDevice, val name: String, val rssi: Int)

    interface Listener {
        fun onDevicesChanged(devices: List<DeviceItem>)
        fun onStateChanged(text: String, connected: Boolean)
        fun onReady()
        fun onPacket(packet: ByteArray)
        fun onError(message: String)
    }

    private val appContext = context.applicationContext
    private val adapter = (appContext.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager).adapter
    private val handler = Handler(Looper.getMainLooper())
    private val devices = linkedMapOf<String, DeviceItem>()
    private val writes = ArrayDeque<ByteArray>()
    private var scanning = false
    private var gatt: BluetoothGatt? = null
    private var commandCharacteristic: BluetoothGattCharacteristic? = null
    private var writing = false

    private val scanCallback = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            val device = result.device
            val name = result.scanRecord?.deviceName ?: runCatching { device.name }.getOrNull() ?: "未命名 BLE"
            val hasService = result.scanRecord?.serviceUuids?.contains(ParcelUuid(SERVICE_UUID)) == true
            if (!name.startsWith("Mobileye-Interpreter") && !hasService) return
            devices[device.address] = DeviceItem(device, name, result.rssi)
            listener.onDevicesChanged(devices.values.toList())
        }

        override fun onScanFailed(errorCode: Int) {
            scanning = false
            listener.onError("BLE 掃描失敗：$errorCode")
        }
    }

    fun startScan() {
        if (!adapter.isEnabled) {
            listener.onError("請先開啟手機藍牙")
            return
        }
        stopScan()
        devices.clear()
        listener.onDevicesChanged(emptyList())
        scanning = true
        adapter.bluetoothLeScanner?.startScan(scanCallback)
            ?: return listener.onError("手機不支援 BLE 掃描")
        listener.onStateChanged("正在掃描 Mobileye-Interpreter…", false)
        handler.postDelayed({ stopScan() }, SCAN_MS)
    }

    fun stopScan() {
        if (!scanning) return
        runCatching { adapter.bluetoothLeScanner?.stopScan(scanCallback) }
        scanning = false
    }

    fun connect(item: DeviceItem) {
        stopScan()
        disconnect()
        listener.onStateChanged("正在連線 ${item.name}…", false)
        gatt = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            item.device.connectGatt(appContext, false, gattCallback, BluetoothDevice.TRANSPORT_LE)
        } else {
            item.device.connectGatt(appContext, false, gattCallback)
        }
    }

    fun disconnect() {
        writes.clear()
        writing = false
        commandCharacteristic = null
        gatt?.disconnect()
        gatt?.close()
        gatt = null
        listener.onStateChanged("未連線", false)
    }

    fun sendCommand(command: String) {
        val data = (command.trim() + "\n").toByteArray(Charsets.UTF_8)
        writes.addLast(data)
        drainWrites()
    }

    private fun drainWrites() {
        val activeGatt = gatt ?: return
        val characteristic = commandCharacteristic ?: return
        if (writing || writes.isEmpty()) return
        val data = writes.removeFirst()
        writing = true
        val started = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            activeGatt.writeCharacteristic(
                characteristic,
                data,
                BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT,
            ) == 0
        } else {
            characteristic.writeType = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
            characteristic.value = data
            activeGatt.writeCharacteristic(characteristic)
        }
        if (!started) {
            writing = false
            listener.onError("BLE 指令寫入啟動失敗：$commandCharacteristic")
            drainWrites()
        }
    }

    private val gattCallback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(gatt: BluetoothGatt, status: Int, newState: Int) {
            if (newState == BluetoothProfile.STATE_CONNECTED && status == BluetoothGatt.GATT_SUCCESS) {
                listener.onStateChanged("BLE 已連線，正在搜尋服務…", true)
                gatt.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH)
                gatt.requestMtu(247)
                gatt.discoverServices()
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                commandCharacteristic = null
                listener.onStateChanged("連線已中斷（status=$status）", false)
                gatt.close()
                if (this@MobileyeBleClient.gatt === gatt) this@MobileyeBleClient.gatt = null
            }
        }

        override fun onMtuChanged(gatt: BluetoothGatt, mtu: Int, status: Int) {
            listener.onStateChanged("BLE 已連線，MTU=$mtu", true)
        }

        override fun onServicesDiscovered(gatt: BluetoothGatt, status: Int) {
            if (status != BluetoothGatt.GATT_SUCCESS) {
                listener.onError("GATT 服務搜尋失敗：$status")
                return
            }
            val service = gatt.getService(SERVICE_UUID)
            commandCharacteristic = service?.getCharacteristic(COMMAND_UUID)
            val dataCharacteristic = service?.getCharacteristic(DATA_UUID)
            if (commandCharacteristic == null || dataCharacteristic == null) {
                listener.onError("找不到 Mobileye GATT 服務，請確認 ESP32 韌體版本")
                return
            }
            gatt.setCharacteristicNotification(dataCharacteristic, true)
            val cccd = dataCharacteristic.getDescriptor(CCCD_UUID)
            if (cccd == null) {
                listener.onError("DATA characteristic 沒有通知描述元")
                return
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                gatt.writeDescriptor(cccd, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
            } else {
                cccd.value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
                gatt.writeDescriptor(cccd)
            }
        }

        override fun onDescriptorWrite(gatt: BluetoothGatt, descriptor: BluetoothGattDescriptor, status: Int) {
            if (descriptor.uuid == CCCD_UUID && status == BluetoothGatt.GATT_SUCCESS) {
                listener.onStateChanged("Mobileye BLE 已就緒", true)
                listener.onReady()
                drainWrites()
            }
        }

        override fun onCharacteristicWrite(gatt: BluetoothGatt, characteristic: BluetoothGattCharacteristic, status: Int) {
            writing = false
            if (status != BluetoothGatt.GATT_SUCCESS) listener.onError("指令寫入失敗：$status")
            drainWrites()
        }

        @Deprecated("API 33 compatibility")
        override fun onCharacteristicChanged(gatt: BluetoothGatt, characteristic: BluetoothGattCharacteristic) {
            listener.onPacket(characteristic.value?.clone() ?: return)
        }

        override fun onCharacteristicChanged(
            gatt: BluetoothGatt,
            characteristic: BluetoothGattCharacteristic,
            value: ByteArray,
        ) {
            listener.onPacket(value.clone())
        }
    }

    companion object {
        val SERVICE_UUID: UUID = UUID.fromString("63000001-4d45-5945-4144-41534c4f4753")
        val COMMAND_UUID: UUID = UUID.fromString("63000002-4d45-5945-4144-41534c4f4753")
        val DATA_UUID: UUID = UUID.fromString("63000003-4d45-5945-4144-41534c4f4753")
        private val CCCD_UUID: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
        private const val SCAN_MS = 12_000L
    }
}
