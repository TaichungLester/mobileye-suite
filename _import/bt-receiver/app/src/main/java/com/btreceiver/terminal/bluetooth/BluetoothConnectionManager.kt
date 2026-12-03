package com.btreceiver.terminal.bluetooth

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothSocket
import com.btreceiver.terminal.model.ConnectionState
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import java.io.IOException
import java.io.InputStream
import java.util.UUID
import kotlin.coroutines.coroutineContext

/**
 * Owns exactly one Bluetooth Classic RFCOMM (SPP) connection at a time:
 * connect, receive-only read loop, and teardown. Read-only by design - no
 * output stream is ever opened.
 *
 * The in-progress [BluetoothSocket] is published to [socket] *before*
 * [BluetoothSocket.connect] is called (not just after it succeeds), so that
 * an explicit [disconnect] during the "Connecting" phase can close it and
 * unblock the connect call - plain coroutine cancellation has no effect on
 * a blocking socket call.
 */
class BluetoothConnectionManager {

    private val managerJob = SupervisorJob()
    private val managerScope = CoroutineScope(Dispatchers.IO + managerJob)

    private var connectJob: Job? = null
    private var socket: BluetoothSocket? = null

    private val _connectionState = MutableStateFlow<ConnectionState>(ConnectionState.Disconnected)
    val connectionState: StateFlow<ConnectionState> = _connectionState.asStateFlow()

    /**
     * Raw bytes as read from the socket - deliberately not decoded here.
     * The UI layer needs the same bytes for both the ASCII (UTF-8) and HEX
     * display modes, and decoding is presentation logic, not connection
     * logic.
     */
    private val _receivedBytes = MutableSharedFlow<ByteArray>(extraBufferCapacity = 64)
    val receivedBytes: SharedFlow<ByteArray> = _receivedBytes.asSharedFlow()

    @SuppressLint("MissingPermission")
    fun connect(device: BluetoothDevice, deviceName: String) {
        cancelActiveWork()
        _connectionState.value = ConnectionState.Connecting(deviceName, device.address)

        connectJob = managerScope.launch {
            val newSocket: BluetoothSocket
            try {
                newSocket = device.createRfcommSocketToServiceRecord(SPP_UUID)
            } catch (e: IOException) {
                setFailedIfActive(deviceName, device.address, e.message ?: "無法建立 RFCOMM socket")
                return@launch
            } catch (e: SecurityException) {
                setFailedIfActive(deviceName, device.address, "缺少藍牙連線權限")
                return@launch
            }

            socket = newSocket
            try {
                newSocket.connect()
                _connectionState.value = ConnectionState.Connected(deviceName, device.address)
                readLoop(newSocket.inputStream, deviceName, device.address)
            } catch (e: IOException) {
                closeAndClear(newSocket)
                setFailedIfActive(deviceName, device.address, e.message ?: "RFCOMM 連線失敗")
            } catch (e: SecurityException) {
                closeAndClear(newSocket)
                setFailedIfActive(deviceName, device.address, "缺少藍牙連線權限")
            }
        }
    }

    private suspend fun readLoop(input: InputStream, deviceName: String, address: String) {
        val buffer = ByteArray(1024)
        try {
            while (true) {
                val count = input.read(buffer)
                if (count == -1) {
                    if (coroutineContext.isActive) {
                        _connectionState.value = ConnectionState.ConnectionLost(deviceName, address)
                    }
                    break
                }
                if (count > 0) {
                    _receivedBytes.emit(buffer.copyOf(count))
                }
            }
        } catch (e: IOException) {
            if (coroutineContext.isActive) {
                _connectionState.value = ConnectionState.ConnectionLost(deviceName, address)
            }
        }
    }

    private fun setFailedIfActive(deviceName: String, address: String, reason: String) {
        if (connectJob?.isActive == true) {
            _connectionState.value = ConnectionState.Failed(deviceName, address, reason)
        }
    }

    /** User-initiated disconnect. Safe to call from any state, including mid-connect. */
    fun disconnect() {
        val wasActive = connectJob?.isActive == true
        cancelActiveWork()
        if (wasActive || _connectionState.value !is ConnectionState.Disconnected) {
            _connectionState.value = ConnectionState.Disconnected
        }
    }

    private fun cancelActiveWork() {
        connectJob?.cancel()
        connectJob = null
        closeAndClear(socket)
    }

    private fun closeAndClear(s: BluetoothSocket?) {
        try {
            s?.close()
        } catch (e: IOException) {
            // Already closed / closing - nothing to do.
        }
        if (socket === s) {
            socket = null
        }
    }

    /** Call once, when the owning component is truly finished (e.g. ViewModel.onCleared). */
    fun release() {
        cancelActiveWork()
        managerJob.cancel()
    }

    companion object {
        val SPP_UUID: UUID = UUID.fromString("00001101-0000-1000-8000-00805F9B34FB")
    }
}
