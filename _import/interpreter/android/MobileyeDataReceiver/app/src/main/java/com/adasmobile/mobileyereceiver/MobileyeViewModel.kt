package com.adasmobile.mobileyereceiver

import android.app.Application
import android.os.Environment
import androidx.lifecycle.AndroidViewModel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import java.io.ByteArrayOutputStream
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

class MobileyeViewModel(application: Application) : AndroidViewModel(application), MobileyeBleClient.Listener {
    private val client = MobileyeBleClient(application, this)

    private val _devices = MutableStateFlow<List<MobileyeBleClient.DeviceItem>>(emptyList())
    val devices: StateFlow<List<MobileyeBleClient.DeviceItem>> = _devices.asStateFlow()
    private val _status = MutableStateFlow("未連線")
    val status: StateFlow<String> = _status.asStateFlow()
    private val _connected = MutableStateFlow(false)
    val connected: StateFlow<Boolean> = _connected.asStateFlow()
    private val _logs = MutableStateFlow<List<String>>(emptyList())
    val logs: StateFlow<List<String>> = _logs.asStateFlow()
    private val _events = MutableStateFlow<List<String>>(emptyList())
    val events: StateFlow<List<String>> = _events.asStateFlow()
    private val _files = MutableStateFlow<List<String>>(emptyList())
    val files: StateFlow<List<String>> = _files.asStateFlow()
    private val _vehicleId = MutableStateFlow("")
    val vehicleId: StateFlow<String> = _vehicleId.asStateFlow()

    private var pin = "630630"
    private val statusBuffer = StringBuilder()
    private val liveBuffer = StringBuilder()
    private var downloadName: String? = null
    private val downloadBytes = ByteArrayOutputStream()
    private var liveFile: File? = null

    fun scan() = client.startScan()
    fun connect(item: MobileyeBleClient.DeviceItem, pin: String) {
        this.pin = pin.ifBlank { "630630" }
        client.connect(item)
    }
    fun disconnect() = client.disconnect()
    fun info() = client.sendCommand("INFO")
    fun listFiles() {
        _files.value = emptyList()
        client.sendCommand("LIST")
    }
    fun raw() = client.sendCommand("RAW")
    fun setVehicle(vehicleId: String) {
        val safe = vehicleId.trim()
        if (!safe.matches(Regex("[A-Za-z0-9_-]{1,23}"))) {
            addLog("車號只能使用 1–23 個英數字、- 或 _")
            return
        }
        client.sendCommand("SET VEHICLE $safe")
    }
    fun liveOn() {
        val dir = receiverDirectory()
        val stamp = SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(Date())
        liveFile = File(dir, "AT35_Live_$stamp.csv").apply {
            writeText("received_at,event,description\n")
        }
        client.sendCommand("LIVE ON")
    }
    fun liveOff() {
        client.sendCommand("LIVE OFF")
        liveFile?.let { addLog("即時資料已保存：${it.absolutePath}") }
        liveFile = null
    }
    fun download(name: String) {
        val safe = name.trim()
        if (!safe.matches(Regex("[A-Za-z0-9_.-]{1,40}"))) {
            addLog("檔名格式不正確")
            return
        }
        downloadName = safe
        downloadBytes.reset()
        addLog("開始下載 $safe")
        client.sendCommand("GET $safe 0")
    }
    fun clear() {
        _logs.value = emptyList()
        _events.value = emptyList()
    }

    override fun onDevicesChanged(devices: List<MobileyeBleClient.DeviceItem>) {
        _devices.value = devices
    }

    override fun onStateChanged(text: String, connected: Boolean) {
        _status.value = text
        _connected.value = connected
        addLog(text)
    }

    override fun onReady() {
        client.sendCommand("AUTH $pin")
    }

    override fun onPacket(packet: ByteArray) {
        when (val decoded = MobileyePacketParser.parse(packet)) {
            is ReceiverPacket.StatusText -> receiveStatus(decoded.text)
            is ReceiverPacket.LiveText -> receiveLive(decoded.text)
            is ReceiverPacket.FileChunk -> receiveFile(decoded)
            is ReceiverPacket.RawCan -> {
                val bytes = decoded.data.take(decoded.dlc.coerceAtMost(8)).joinToString(" ") { "%02X".format(it) }
                addLog("CAN %03X [%d] %s @%dms".format(decoded.id, decoded.dlc, bytes, decoded.timestampMs))
            }
            is ReceiverPacket.Unknown -> addLog("未知封包 type=${decoded.type}, len=${decoded.data.size}")
            null -> Unit
        }
    }

    override fun onError(message: String) {
        addLog("錯誤：$message")
    }

    private fun receiveStatus(text: String) {
        statusBuffer.append(text)
        while (true) {
            val newline = statusBuffer.indexOf("\n")
            if (newline < 0) break
            val line = statusBuffer.substring(0, newline).trimEnd('\r')
            statusBuffer.delete(0, newline + 1)
            if (line.isNotEmpty()) handleStatusLine(line)
        }
    }

    private fun handleStatusLine(line: String) {
        addLog(line)
        Regex("(?:^|\\s)vehicle=([^\\s]+)").find(line)?.groupValues?.getOrNull(1)?.let {
            _vehicleId.value = it
        }
        if (line == "OK AUTH") {
            val now = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(Date())
            client.sendCommand("TIME $now")
            client.sendCommand("INFO")
        }
        if (line == "GET END") finishDownload()
        if (line.endsWith(".csv", ignoreCase = true)) {
            _files.value = (_files.value + line.trim()).distinct()
        } else {
            Regex("[A-Za-z0-9_.-]+\\.csv", RegexOption.IGNORE_CASE).findAll(line).forEach {
                _files.value = (_files.value + it.value).distinct()
            }
        }
    }

    private fun receiveLive(text: String) {
        liveBuffer.append(text)
        while (true) {
            val start = liveBuffer.indexOf("\$")
            if (start < 0) {
                if (liveBuffer.length > 256) liveBuffer.clear()
                return
            }
            if (start > 0) liveBuffer.delete(0, start)
            val end = liveBuffer.indexOf("#")
            if (end < 0) return
            val event = liveBuffer.substring(0, end + 1)
            liveBuffer.delete(0, end + 1)
            val stamp = SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS", Locale.US).format(Date())
            val description = eventDescription(event)
            val suffix = if (description.isEmpty()) "" else "  $description"
            _events.value = (_events.value + "$stamp  $event$suffix").takeLast(MAX_LINES)
            liveFile?.appendText("$stamp,\"$event\",\"$description\"\n")
        }
    }

    private fun eventDescription(event: String): String = when {
        event.startsWith("\$B1,") -> "左邊鏡頭－行人碰撞警示"
        event.startsWith("\$B2,") -> "左邊鏡頭－行人危險區域"
        event.startsWith("\$B3,") -> "右邊鏡頭－行人碰撞警示"
        event.startsWith("\$B4,") -> "右邊鏡頭－行人危險區域"
        event.startsWith("\$B5,") -> "前方 MOIS 鏡頭－行人碰撞警示"
        event.startsWith("\$B6,") -> "前方 MOIS 鏡頭－行人危險區域"
        else -> ""
    }

    private fun receiveFile(chunk: ReceiverPacket.FileChunk) {
        if (downloadName == null) return
        if (chunk.offset != downloadBytes.size().toLong()) {
            addLog("下載位移錯誤：預期 ${downloadBytes.size()}，收到 ${chunk.offset}")
            return
        }
        downloadBytes.write(chunk.data)
        _status.value = "下載中：${downloadName} (${downloadBytes.size()} bytes)"
    }

    private fun finishDownload() {
        val name = downloadName ?: return
        if (downloadBytes.size() == 0) {
            addLog("下載失敗：$name 未收到任何資料")
            _status.value = "下載失敗：CSV 為空"
            downloadName = null
            downloadBytes.reset()
            return
        }
        val file = File(receiverDirectory(), name)
        file.writeBytes(downloadBytes.toByteArray())
        addLog("下載完成：${file.absolutePath} (${file.length()} bytes)")
        _status.value = "下載完成：$name"
        downloadName = null
        downloadBytes.reset()
    }

    private fun receiverDirectory(): File {
        val base = getApplication<Application>().getExternalFilesDir(Environment.DIRECTORY_DOCUMENTS)
            ?: getApplication<Application>().filesDir
        return File(base, "MobileyeReceiver").apply { mkdirs() }
    }

    private fun addLog(text: String) {
        val stamp = SimpleDateFormat("HH:mm:ss", Locale.US).format(Date())
        _logs.value = (_logs.value + "$stamp  $text").takeLast(MAX_LINES)
    }

    override fun onCleared() {
        client.disconnect()
        super.onCleared()
    }

    companion object {
        private const val MAX_LINES = 200
    }
}
