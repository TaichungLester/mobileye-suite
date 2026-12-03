package com.adasmobile.mobileyereceiver

import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.view.View
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.launch

class MainActivity : AppCompatActivity() {
    private val viewModel: MobileyeViewModel by viewModels()
    private lateinit var pinEdit: EditText
    private lateinit var vehicleEdit: EditText
    private lateinit var fileNameEdit: EditText
    private lateinit var deviceContainer: LinearLayout
    private lateinit var statusText: TextView
    private lateinit var fileListText: TextView
    private lateinit var eventText: TextView
    private lateinit var logText: TextView

    private val permissionLauncher = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions(),
    ) { grants ->
        if (grants.values.all { it }) viewModel.scan()
        else logText.text = "請授予藍牙權限後再掃描"
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        pinEdit = findViewById(R.id.pinEdit)
        vehicleEdit = findViewById(R.id.vehicleEdit)
        fileNameEdit = findViewById(R.id.fileNameEdit)
        deviceContainer = findViewById(R.id.deviceContainer)
        statusText = findViewById(R.id.statusText)
        fileListText = findViewById(R.id.fileListText)
        eventText = findViewById(R.id.eventText)
        logText = findViewById(R.id.logText)

        findViewById<Button>(R.id.scanButton).setOnClickListener { scanWithPermission() }
        findViewById<Button>(R.id.disconnectButton).setOnClickListener { viewModel.disconnect() }
        findViewById<Button>(R.id.infoButton).setOnClickListener { viewModel.info() }
        findViewById<Button>(R.id.listButton).setOnClickListener { viewModel.listFiles() }
        findViewById<Button>(R.id.rawButton).setOnClickListener { viewModel.raw() }
        findViewById<Button>(R.id.rulesButton).setOnClickListener {
            findViewById<TextView>(R.id.rulesText).apply {
                visibility = if (visibility == View.VISIBLE) View.GONE else View.VISIBLE
            }
        }
        findViewById<Button>(R.id.setVehicleButton).setOnClickListener {
            viewModel.setVehicle(vehicleEdit.text.toString())
        }
        findViewById<Button>(R.id.liveOnButton).setOnClickListener { viewModel.liveOn() }
        findViewById<Button>(R.id.liveOffButton).setOnClickListener { viewModel.liveOff() }
        findViewById<Button>(R.id.clearButton).setOnClickListener { viewModel.clear() }
        findViewById<Button>(R.id.downloadButton).setOnClickListener {
            viewModel.download(fileNameEdit.text.toString())
        }

        lifecycleScope.launch {
            repeatOnLifecycle(Lifecycle.State.STARTED) {
                launch { viewModel.status.collect { statusText.text = it } }
                launch { viewModel.devices.collect(::renderDevices) }
                launch { viewModel.logs.collect { logText.text = it.joinToString("\n") } }
                launch { viewModel.events.collect { eventText.text = it.joinToString("\n") } }
                launch {
                    viewModel.vehicleId.collect { id ->
                        if (id.isNotBlank() && vehicleEdit.text.toString() != id) vehicleEdit.setText(id)
                    }
                }
                launch {
                    viewModel.files.collect { files ->
                        fileListText.text = if (files.isEmpty()) "尚無檔案" else files.joinToString("\n")
                        if (fileNameEdit.text.isBlank() && files.isNotEmpty()) fileNameEdit.setText(files.first())
                    }
                }
            }
        }
    }

    private fun renderDevices(devices: List<MobileyeBleClient.DeviceItem>) {
        deviceContainer.removeAllViews()
        if (devices.isEmpty()) {
            deviceContainer.addView(TextView(this).apply { text = "尚未找到裝置" })
            return
        }
        devices.forEach { item ->
            deviceContainer.addView(Button(this).apply {
                text = "${item.name}  ${item.device.address}  ${item.rssi} dBm"
                isAllCaps = false
                setOnClickListener { viewModel.connect(item, pinEdit.text.toString()) }
            })
        }
    }

    private fun scanWithPermission() {
        val required = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
        } else {
            arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)
        }
        val missing = required.filter {
            ContextCompat.checkSelfPermission(this, it) != PackageManager.PERMISSION_GRANTED
        }
        if (missing.isEmpty()) viewModel.scan() else permissionLauncher.launch(missing.toTypedArray())
    }
}
