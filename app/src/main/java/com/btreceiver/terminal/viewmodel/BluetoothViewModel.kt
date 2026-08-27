package com.btreceiver.terminal.viewmodel

import android.app.Application
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.btreceiver.terminal.can.Camera
import com.btreceiver.terminal.can.DecodedFrame
import com.btreceiver.terminal.can.MobileyeInterpreterParser
import com.btreceiver.terminal.can.WarningEventCounter
import com.btreceiver.terminal.can.applyFrame
import com.btreceiver.terminal.model.BluetoothDeviceItem
import com.btreceiver.terminal.model.CameraReceptionStatus
import com.btreceiver.terminal.model.ConnectionState
import com.btreceiver.terminal.model.DisplayMode
import com.btreceiver.terminal.model.MobileyeWarningState
import com.btreceiver.terminal.model.WarningCountThresholds
import com.btreceiver.terminal.model.WarningStats
import com.btreceiver.terminal.repository.BluetoothRepository
import com.btreceiver.terminal.repository.BluetoothSupportState
import com.btreceiver.terminal.utils.IncrementalUtf8Decoder
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import java.io.ByteArrayOutputStream

/**
 * MVVM glue between [BluetoothRepository] and the UI. Owns the line-buffering
 * for received data: [BluetoothRepository.receivedBytes] delivers raw socket
 * reads (which may split mid-character or mid-line), and this class turns
 * them into a stable list of display lines - in either ASCII (UTF-8
 * decoded) or HEX form - where only the last entry - the in-progress
 * line/row - ever mutates in place.
 *
 * All raw bytes are kept in [rawBytesBuffer] so that switching [DisplayMode]
 * retroactively re-renders everything received so far, not just what
 * arrives after the switch.
 */
class BluetoothViewModel(application: Application) : AndroidViewModel(application) {

    private val repository = BluetoothRepository(application.applicationContext)

    val pairedDevices: StateFlow<List<BluetoothDeviceItem>> = repository.pairedDevices
    val discoveredDevices: StateFlow<List<BluetoothDeviceItem>> = repository.discoveredDevices
    val isScanning: StateFlow<Boolean> = repository.isScanning
    val bluetoothState: StateFlow<BluetoothSupportState> = repository.bluetoothState
    val connectionState: StateFlow<ConnectionState> = repository.connectionState
    val events: SharedFlow<String> = repository.events

    private val rawBytesBuffer = ByteArrayOutputStream()

    private var asciiDecoder = IncrementalUtf8Decoder()
    private val asciiCompletedLines = mutableListOf<String>()
    private var asciiPartialLine = ""

    private val hexCompletedLines = mutableListOf<String>()
    private val hexPendingRow = mutableListOf<Byte>()

    private val _displayMode = MutableStateFlow(DisplayMode.ASCII)
    val displayMode: StateFlow<DisplayMode> = _displayMode.asStateFlow()

    private val _receivedLines = MutableStateFlow<List<String>>(emptyList())
    val receivedLines: StateFlow<List<String>> = _receivedLines.asStateFlow()

    private val canParser = MobileyeInterpreterParser()
    private val _canWarningState = MutableStateFlow(MobileyeWarningState())
    val canWarningState: StateFlow<MobileyeWarningState> = _canWarningState.asStateFlow()
    private var canStaleWatchdog: Job? = null

    private val warningEventCounter = WarningEventCounter()
    private val _warningStats = MutableStateFlow(WarningStats())
    val warningStats: StateFlow<WarningStats> = _warningStats.asStateFlow()

    private val _warningCountThresholds = MutableStateFlow(WarningCountThresholds())
    val warningCountThresholds: StateFlow<WarningCountThresholds> = _warningCountThresholds.asStateFlow()

    private val _cameraReceptionStatus = MutableStateFlow(CameraReceptionStatus())
    val cameraReceptionStatus: StateFlow<CameraReceptionStatus> = _cameraReceptionStatus.asStateFlow()
    private val cameraWatchdogs = mutableMapOf<Camera, Job>()

    init {
        repository.start()
        viewModelScope.launch {
            repository.receivedBytes.collect { bytes -> appendReceived(bytes) }
        }
        viewModelScope.launch {
            repository.connectionState.collect { state ->
                if (state !is ConnectionState.Connected) {
                    canStaleWatchdog?.cancel()
                    _canWarningState.value = MobileyeWarningState()
                    cameraWatchdogs.values.forEach { it.cancel() }
                    cameraWatchdogs.clear()
                    _cameraReceptionStatus.value = CameraReceptionStatus()
                }
            }
        }
    }

    fun setDisplayMode(mode: DisplayMode) {
        if (_displayMode.value == mode) return
        _displayMode.value = mode
        val all = rawBytesBuffer.toByteArray()
        asciiDecoder = IncrementalUtf8Decoder()
        asciiCompletedLines.clear()
        asciiPartialLine = ""
        hexCompletedLines.clear()
        hexPendingRow.clear()
        appendToActiveMode(all)
        publishReceivedLines()
    }

    private fun appendReceived(bytes: ByteArray) {
        rawBytesBuffer.write(bytes)
        appendToActiveMode(bytes)
        publishReceivedLines()

        val frames = canParser.feed(bytes)
        if (frames.isNotEmpty()) {
            _canWarningState.value = frames.fold(_canWarningState.value) { state, frame -> state.applyFrame(frame) }
            _warningStats.value = warningEventCounter.update(_canWarningState.value)
            frames.forEach(::trackCameraReception)
        }
        restartCanStaleWatchdog()
    }

    /**
     * Tracks per-camera reception independently of [MobileyeWarningState],
     * which only holds the latest *value* and can't tell "clear" apart from
     * "this camera stopped sending". Each camera gets its own short-lived
     * watchdog so one camera going quiet doesn't affect the others.
     */
    private fun trackCameraReception(frame: DecodedFrame) {
        val camera = (frame as? DecodedFrame.FrameCamera)?.camera ?: return
        _cameraReceptionStatus.value = _cameraReceptionStatus.value.withReceived(camera, true)
        cameraWatchdogs[camera]?.cancel()
        cameraWatchdogs[camera] = viewModelScope.launch {
            delay(CAN_STALE_TIMEOUT_MS)
            _cameraReceptionStatus.value = _cameraReceptionStatus.value.withReceived(camera, false)
        }
    }

    private fun CameraReceptionStatus.withReceived(camera: Camera, received: Boolean): CameraReceptionStatus =
        when (camera) {
            Camera.REAR_LEFT -> copy(rearLeftReceived = received)
            Camera.REAR_RIGHT -> copy(rearRightReceived = received)
            Camera.FRONT_SIDE -> copy(frontSideReceived = received)
        }

    /**
     * The dashboard only shows the latest value seen for each signal, so if
     * the source stops sending entirely (test script finished, box powered
     * off, mid-warning disconnect) a warning icon would otherwise stay lit
     * forever. Clear everything back to defaults after a short silence.
     */
    private fun restartCanStaleWatchdog() {
        canStaleWatchdog?.cancel()
        canStaleWatchdog = viewModelScope.launch {
            delay(CAN_STALE_TIMEOUT_MS)
            _canWarningState.value = MobileyeWarningState()
        }
    }

    private fun appendToActiveMode(bytes: ByteArray) {
        when (_displayMode.value) {
            DisplayMode.ASCII -> appendAscii(bytes)
            DisplayMode.HEX -> appendHex(bytes)
        }
    }

    private fun appendAscii(bytes: ByteArray) {
        val text = asciiDecoder.feed(bytes, bytes.size)
        val combined = asciiPartialLine + text
        val parts = combined.split("\n")
        for (i in 0 until parts.size - 1) {
            asciiCompletedLines.add(parts[i].removeSuffix("\r"))
        }
        asciiPartialLine = parts.last()
    }

    private fun appendHex(bytes: ByteArray) {
        for (b in bytes) {
            hexPendingRow.add(b)
            if (hexPendingRow.size == HEX_ROW_SIZE) {
                hexCompletedLines.add(formatHexRow(hexPendingRow))
                hexPendingRow.clear()
            }
        }
    }

    private fun formatHexRow(bytes: List<Byte>): String =
        bytes.joinToString(" ") { "%02X".format(it) }

    private fun publishReceivedLines() {
        _receivedLines.value = when (_displayMode.value) {
            DisplayMode.ASCII -> if (asciiPartialLine.isEmpty()) {
                asciiCompletedLines.toList()
            } else {
                asciiCompletedLines + asciiPartialLine
            }

            DisplayMode.HEX -> if (hexPendingRow.isEmpty()) {
                hexCompletedLines.toList()
            } else {
                hexCompletedLines + formatHexRow(hexPendingRow)
            }
        }
    }

    fun clearReceived() {
        rawBytesBuffer.reset()
        asciiDecoder = IncrementalUtf8Decoder()
        asciiCompletedLines.clear()
        asciiPartialLine = ""
        hexCompletedLines.clear()
        hexPendingRow.clear()
        _receivedLines.value = emptyList()
    }

    fun resetWarningStats() {
        warningEventCounter.reset()
        _warningStats.value = WarningStats()
    }

    /** Clamped to sane bounds so a typo (e.g. "0" or a huge number) can't break the counter. */
    fun setWarningCountThresholds(mergeGapSeconds: Double, continuousCapSeconds: Double) {
        val safeMergeGap = mergeGapSeconds.coerceIn(MIN_MERGE_GAP_SECONDS, MAX_MERGE_GAP_SECONDS)
        val safeContinuousCap = continuousCapSeconds.coerceIn(MIN_CONTINUOUS_CAP_SECONDS, MAX_CONTINUOUS_CAP_SECONDS)
        warningEventCounter.setThresholds(
            mergeGapMs = (safeMergeGap * 1000).toLong(),
            continuousCapMs = (safeContinuousCap * 1000).toLong(),
        )
        _warningCountThresholds.value = WarningCountThresholds(safeMergeGap, safeContinuousCap)
    }

    fun refreshBluetoothState() = repository.refreshBluetoothState()

    fun refreshPairedDevices() = repository.refreshPairedDevices()

    fun startScan(): Boolean = repository.startScan()

    fun stopScan() = repository.stopScan()

    fun pairDevice(item: BluetoothDeviceItem) = repository.pairDevice(item)

    fun unpairDevice(item: BluetoothDeviceItem) = repository.unpairDevice(item)

    fun connect(item: BluetoothDeviceItem) = repository.connect(item)

    fun disconnect() = repository.disconnect()

    override fun onCleared() {
        super.onCleared()
        repository.release()
    }

    companion object {
        private const val HEX_ROW_SIZE = 8
        private const val CAN_STALE_TIMEOUT_MS = 1500L
        private const val MIN_MERGE_GAP_SECONDS = 0.1
        private const val MAX_MERGE_GAP_SECONDS = 60.0
        private const val MIN_CONTINUOUS_CAP_SECONDS = 0.5
        private const val MAX_CONTINUOUS_CAP_SECONDS = 300.0
    }
}
