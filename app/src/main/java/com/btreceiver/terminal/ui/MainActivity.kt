package com.btreceiver.terminal.ui

import android.bluetooth.BluetoothAdapter
import android.content.Intent
import android.graphics.PorterDuff
import android.graphics.PorterDuffColorFilter
import android.os.Bundle
import android.util.Log
import android.view.Menu
import android.view.MenuItem
import android.view.View
import android.widget.ImageView
import android.widget.TextView
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.recyclerview.widget.LinearLayoutManager
import com.btreceiver.terminal.R
import com.btreceiver.terminal.databinding.ActivityMainBinding
import com.btreceiver.terminal.model.BluetoothDeviceItem
import com.btreceiver.terminal.model.ConnectionState
import com.btreceiver.terminal.model.DisplayMode
import com.btreceiver.terminal.model.CameraReceptionStatus
import com.btreceiver.terminal.model.MobileyeWarningState
import com.btreceiver.terminal.model.WarningCountThresholds
import com.btreceiver.terminal.model.WarningStats
import com.btreceiver.terminal.repository.BluetoothSupportState
import com.btreceiver.terminal.utils.PermissionUtils
import com.btreceiver.terminal.viewmodel.BluetoothViewModel
import com.google.android.material.snackbar.Snackbar
import com.google.android.material.tabs.TabLayout
import kotlinx.coroutines.launch

class MainActivity : AppCompatActivity() {

    private lateinit var binding: ActivityMainBinding
    private val viewModel: BluetoothViewModel by viewModels()

    private lateinit var pairedAdapter: BluetoothDeviceAdapter
    private lateinit var nearbyAdapter: BluetoothDeviceAdapter
    private lateinit var receivedAdapter: ReceivedLineAdapter

    /** Action deferred until the user grants the permissions requested by [permissionLauncher]. */
    private var pendingPermissionAction: (() -> Unit)? = null

    private val permissionLauncher = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { results ->
        val action = pendingPermissionAction
        pendingPermissionAction = null
        if (results.values.all { it }) {
            action?.invoke()
        } else {
            Snackbar.make(binding.root, R.string.error_permission_denied, Snackbar.LENGTH_LONG).show()
        }
    }

    private val enableBluetoothLauncher = registerForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) {
        // Regardless of resultCode (some OEMs report it unreliably), re-read the
        // real adapter state; ACTION_STATE_CHANGED will also update this reactively.
        viewModel.refreshBluetoothState()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        binding = ActivityMainBinding.inflate(layoutInflater)
        setContentView(binding.root)
        setSupportActionBar(binding.toolbar)

        setupRecyclerViews()
        setupClickListeners()
        setupTabs()
        observeViewModel()
    }

    override fun onStart() {
        super.onStart()
        viewModel.refreshBluetoothState()
        viewModel.refreshPairedDevices()
    }

    override fun onCreateOptionsMenu(menu: Menu): Boolean {
        menuInflater.inflate(R.menu.main_menu, menu)
        return true
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean {
        if (item.itemId == R.id.action_about) {
            showAboutDialog()
            return true
        }
        return super.onOptionsItemSelected(item)
    }

    private fun showAboutDialog() {
        val versionName = packageManager.getPackageInfo(packageName, 0).versionName
        val message = getString(
            R.string.about_message,
            getString(R.string.app_name),
            versionName,
            getString(R.string.about_created_date),
        )
        AlertDialog.Builder(this)
            .setTitle(R.string.about_title)
            .setMessage(message)
            .setPositiveButton(R.string.action_ok, null)
            .show()
    }

    private fun setupRecyclerViews() {
        pairedAdapter = BluetoothDeviceAdapter(
            onConnectClick = { item -> ensurePermissions { viewModel.connect(item) } },
            onDisconnectClick = { viewModel.disconnect() },
            onPairClick = { item -> ensurePermissions { viewModel.pairDevice(item) } },
            onUnpairClick = { item -> ensurePermissions { viewModel.unpairDevice(item) } },
        )
        binding.pairedRecyclerView.layoutManager = LinearLayoutManager(this)
        binding.pairedRecyclerView.adapter = pairedAdapter

        nearbyAdapter = BluetoothDeviceAdapter(
            onConnectClick = { item -> ensurePermissions { viewModel.connect(item) } },
            onDisconnectClick = { viewModel.disconnect() },
            onPairClick = { item -> ensurePermissions { viewModel.pairDevice(item) } },
            onUnpairClick = { item -> ensurePermissions { viewModel.unpairDevice(item) } },
        )
        binding.nearbyRecyclerView.layoutManager = LinearLayoutManager(this)
        binding.nearbyRecyclerView.adapter = nearbyAdapter

        receivedAdapter = ReceivedLineAdapter()
        binding.receivedRecyclerView.layoutManager = LinearLayoutManager(this)
        binding.receivedRecyclerView.adapter = receivedAdapter
    }

    private fun setupClickListeners() {
        binding.scanButton.setOnClickListener {
            ensurePermissions { startScanIfBluetoothReady() }
        }
        binding.enableBluetoothButton.setOnClickListener {
            enableBluetoothLauncher.launch(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE))
        }
        binding.refreshPairedButton.setOnClickListener {
            ensurePermissions { viewModel.refreshPairedDevices() }
        }
        binding.disconnectButton.setOnClickListener {
            viewModel.disconnect()
        }
        binding.clearButton.setOnClickListener {
            viewModel.clearReceived()
        }
        binding.displayModeToggleGroup.addOnButtonCheckedListener { _, checkedId, isChecked ->
            if (!isChecked) return@addOnButtonCheckedListener
            val mode = if (checkedId == binding.displayModeHexButton.id) {
                DisplayMode.HEX
            } else {
                DisplayMode.ASCII
            }
            viewModel.setDisplayMode(mode)
        }
        binding.resetStatsButton.setOnClickListener {
            viewModel.resetWarningStats()
        }
        binding.applyThresholdsButton.setOnClickListener {
            applyWarningCountThresholds()
        }
    }

    private fun applyWarningCountThresholds() {
        val mergeGap = binding.mergeGapInput.text?.toString()?.toDoubleOrNull()
        val continuousCap = binding.continuousCapInput.text?.toString()?.toDoubleOrNull()
        if (mergeGap == null || continuousCap == null) {
            Snackbar.make(binding.root, R.string.error_invalid_thresholds, Snackbar.LENGTH_LONG).show()
            return
        }
        viewModel.setWarningCountThresholds(mergeGap, continuousCap)
    }

    private fun setupTabs() {
        binding.mainTabLayout.addOnTabSelectedListener(object : TabLayout.OnTabSelectedListener {
            override fun onTabSelected(tab: TabLayout.Tab) {
                binding.bluetoothPage.visibility = if (tab.position == 0) View.VISIBLE else View.GONE
                binding.warningDashboardPage.visibility = if (tab.position == 1) View.VISIBLE else View.GONE
                binding.warningStatsPage.visibility = if (tab.position == 2) View.VISIBLE else View.GONE
            }

            override fun onTabUnselected(tab: TabLayout.Tab) = Unit
            override fun onTabReselected(tab: TabLayout.Tab) = Unit
        })
    }

    private fun startScanIfBluetoothReady() {
        when (viewModel.bluetoothState.value) {
            BluetoothSupportState.ENABLED -> viewModel.startScan()
            BluetoothSupportState.DISABLED ->
                Snackbar.make(binding.root, R.string.error_bluetooth_disabled, Snackbar.LENGTH_LONG).show()
            BluetoothSupportState.NOT_SUPPORTED ->
                Snackbar.make(binding.root, R.string.error_bluetooth_not_supported, Snackbar.LENGTH_LONG).show()
        }
    }

    private fun ensurePermissions(action: () -> Unit) {
        val required = PermissionUtils.requiredRuntimePermissions()
        val granted = PermissionUtils.hasAllPermissions(this)
        Log.d(TAG, "ensurePermissions: required=${required.toList()} granted=$granted")
        if (granted) {
            action()
        } else {
            pendingPermissionAction = action
            permissionLauncher.launch(required)
        }
    }

    private fun observeViewModel() {
        lifecycleScope.launch {
            repeatOnLifecycle(Lifecycle.State.STARTED) {
                launch { viewModel.bluetoothState.collect(::renderBluetoothState) }
                launch { viewModel.isScanning.collect(::renderScanningState) }
                launch { viewModel.pairedDevices.collect(::renderPairedDevices) }
                launch { viewModel.discoveredDevices.collect(::renderDiscoveredDevices) }
                launch { viewModel.connectionState.collect(::renderConnectionState) }
                launch { viewModel.receivedLines.collect(::renderReceivedLines) }
                launch { viewModel.canWarningState.collect(::renderCanWarningState) }
                launch { viewModel.cameraReceptionStatus.collect(::renderCameraReceptionStatus) }
                launch { viewModel.warningStats.collect(::renderWarningStats) }
                launch { viewModel.warningCountThresholds.collect(::renderWarningCountThresholds) }
                launch { viewModel.events.collect { message -> Snackbar.make(binding.root, message, Snackbar.LENGTH_SHORT).show() } }
            }
        }
    }

    private fun renderBluetoothState(state: BluetoothSupportState) {
        when (state) {
            BluetoothSupportState.NOT_SUPPORTED -> {
                binding.bluetoothStatusText.setText(R.string.status_bluetooth_not_supported)
                binding.enableBluetoothButton.visibility = View.GONE
                binding.scanButton.isEnabled = false
            }
            BluetoothSupportState.DISABLED -> {
                binding.bluetoothStatusText.setText(R.string.status_bluetooth_disabled)
                binding.enableBluetoothButton.visibility = View.VISIBLE
                binding.scanButton.isEnabled = true
            }
            BluetoothSupportState.ENABLED -> {
                binding.bluetoothStatusText.setText(R.string.status_bluetooth_enabled)
                binding.enableBluetoothButton.visibility = View.GONE
                binding.scanButton.isEnabled = true
            }
        }
    }

    private fun renderScanningState(isScanning: Boolean) {
        binding.scanProgressBar.visibility = if (isScanning) View.VISIBLE else View.GONE
        binding.scanButton.isEnabled = !isScanning && viewModel.bluetoothState.value != BluetoothSupportState.NOT_SUPPORTED
    }

    private fun renderPairedDevices(items: List<BluetoothDeviceItem>) {
        pairedAdapter.submitList(items)
        binding.pairedEmptyText.visibility = if (items.isEmpty()) View.VISIBLE else View.GONE
        binding.pairedRecyclerView.visibility = if (items.isEmpty()) View.GONE else View.VISIBLE
    }

    private fun renderDiscoveredDevices(items: List<BluetoothDeviceItem>) {
        nearbyAdapter.submitList(items)
        binding.nearbyEmptyText.visibility = if (items.isEmpty()) View.VISIBLE else View.GONE
        binding.nearbyRecyclerView.visibility = if (items.isEmpty()) View.GONE else View.VISIBLE
    }

    private fun renderConnectionState(state: ConnectionState) {
        val (text, canDisconnect) = when (state) {
            is ConnectionState.Disconnected ->
                getString(R.string.status_disconnected) to false

            is ConnectionState.Connecting ->
                getString(R.string.status_connecting, state.deviceName) to true

            is ConnectionState.Connected ->
                getString(R.string.status_connected, state.deviceName, state.deviceAddress) to true

            is ConnectionState.ConnectionLost ->
                getString(R.string.status_connection_lost, state.deviceName) to false

            is ConnectionState.Failed ->
                getString(R.string.status_connection_failed, state.deviceName, state.reason) to false
        }
        binding.connectionStatusText.text = text
        binding.disconnectButton.isEnabled = canDisconnect

        val colorRes = when (state) {
            is ConnectionState.Connected -> R.color.status_connected
            is ConnectionState.Failed, is ConnectionState.ConnectionLost -> R.color.status_error
            else -> R.color.status_neutral
        }
        binding.connectionStatusText.setTextColor(ContextCompat.getColor(this, colorRes))

        val (activeAddress, isConnected) = when (state) {
            is ConnectionState.Connecting -> state.deviceAddress to false
            is ConnectionState.Connected -> state.deviceAddress to true
            else -> null to false
        }
        pairedAdapter.setActiveConnection(activeAddress, isConnected)
        nearbyAdapter.setActiveConnection(activeAddress, isConnected)
    }

    private fun renderReceivedLines(lines: List<String>) {
        receivedAdapter.submit(lines)
        if (lines.isNotEmpty()) {
            binding.receivedRecyclerView.scrollToPosition(lines.size - 1)
        }
    }

    private fun renderCanWarningState(state: MobileyeWarningState) {
        setSeverityIcon(binding.pedestrianFrontIcon, state.pedestrianFront, R.color.me_pcw_person_present)
        setIconActive(binding.fcwIcon, state.fcw)
        setSeverityIcon(binding.pcwFrontSideIcon, state.pcwFrontSide, R.color.me_pcw_danger_zone)
        setSeverityIcon(binding.pcwRearLeftIcon, state.pcwRearLeft, R.color.me_pcw_danger_zone)
        setSeverityIcon(binding.pcwRearRightIcon, state.pcwRearRight, R.color.me_pcw_danger_zone)

        setIconActive(binding.ldwLeftIcon, state.ldwLeft)
        setIconActive(binding.ldwRightIcon, state.ldwRight)

        binding.speedText.text = if (state.speedKmh != null) {
            getString(R.string.format_speed_kmh, state.speedKmh)
        } else {
            getString(R.string.format_speed_unavailable)
        }

        binding.turnSignalText.text = getString(
            R.string.format_turn_signal,
            when {
                state.leftSignal && state.rightSignal -> getString(R.string.turn_signal_both)
                state.leftSignal -> getString(R.string.turn_signal_left)
                state.rightSignal -> getString(R.string.turn_signal_right)
                else -> getString(R.string.turn_signal_none)
            }
        )

        binding.diagnosticsText.text = getString(
            R.string.format_diagnostics,
            getString(if (state.errorPresent) R.string.error_status_present else R.string.error_status_normal),
            presenceText(state.tamperAlert),
            presenceText(state.failsafe),
            presenceText(state.maintenance),
        )

        when (state.headwayLevel) {
            2 -> {
                binding.headwayCarIcon.visibility = View.VISIBLE
                binding.headwayCarIcon.setImageResource(R.drawable.ic_me_headway_car_red)
                binding.headwaySecondsText.setTextColor(ContextCompat.getColor(this, R.color.me_tsr_ring_active))
            }
            1 -> {
                binding.headwayCarIcon.visibility = View.VISIBLE
                binding.headwayCarIcon.setImageResource(R.drawable.ic_me_headway_car_green)
                binding.headwaySecondsText.setTextColor(ContextCompat.getColor(this, R.color.status_connected))
            }
            else -> {
                binding.headwayCarIcon.visibility = View.INVISIBLE
                binding.headwaySecondsText.setTextColor(ContextCompat.getColor(this, R.color.me_tsr_text_inactive))
            }
        }
        binding.headwaySecondsText.text = if (state.headwayLevel > 0) {
            getString(R.string.format_headway_seconds, state.headwaySeconds)
        } else {
            getString(R.string.placeholder_dash)
        }
    }

    private fun renderCameraReceptionStatus(status: CameraReceptionStatus) {
        bindCameraStatus(binding.camera610StatusText, R.string.format_camera_status_610, status.rearLeftReceived)
        bindCameraStatus(binding.camera620StatusText, R.string.format_camera_status_620, status.rearRightReceived)
        bindCameraStatus(binding.camera630StatusText, R.string.format_camera_status_630, status.frontSideReceived)
    }

    private fun bindCameraStatus(view: TextView, formatRes: Int, received: Boolean) {
        val statusText = getString(if (received) R.string.status_signal_received else R.string.status_signal_not_received)
        view.text = getString(formatRes, statusText)
        val colorRes = if (received) R.color.status_connected else R.color.me_tsr_text_inactive
        view.setTextColor(ContextCompat.getColor(this, colorRes))
    }

    private fun renderWarningStats(stats: WarningStats) {
        binding.statsFcwText.text = stats.fcw.toString()
        binding.statsLdwLeftText.text = stats.ldwLeft.toString()
        binding.statsLdwRightText.text = stats.ldwRight.toString()
        binding.statsHeadwayText.text = stats.headway.toString()
        binding.statsPedestrianFrontDzText.text = stats.pedestrianFrontDz.toString()
        binding.statsPedestrianFrontPcwText.text = stats.pedestrianFrontPcw.toString()
        binding.statsPcwFrontSideDzText.text = stats.pcwFrontSideDz.toString()
        binding.statsPcwFrontSidePcwText.text = stats.pcwFrontSidePcw.toString()
        binding.statsPcwRearLeftDzText.text = stats.pcwRearLeftDz.toString()
        binding.statsPcwRearLeftPcwText.text = stats.pcwRearLeftPcw.toString()
        binding.statsPcwRearRightDzText.text = stats.pcwRearRightDz.toString()
        binding.statsPcwRearRightPcwText.text = stats.pcwRearRightPcw.toString()
        binding.statsTotalText.text = stats.total.toString()
    }

    private fun renderWarningCountThresholds(thresholds: WarningCountThresholds) {
        binding.mergeGapInput.setText(formatThresholdSeconds(thresholds.mergeGapSeconds))
        binding.continuousCapInput.setText(formatThresholdSeconds(thresholds.continuousCapSeconds))
    }

    private fun formatThresholdSeconds(seconds: Double): String =
        if (seconds == seconds.toLong().toDouble()) seconds.toLong().toString() else seconds.toString()

    private fun setIconActive(view: ImageView, active: Boolean) {
        view.alpha = if (active) 1f else INACTIVE_ICON_ALPHA
    }

    private fun presenceText(present: Boolean): String =
        getString(if (present) R.string.presence_yes else R.string.presence_no)

    /** 0 = clear, 1 = lower severity (tinted [levelOneColorRes]), 2 = highest severity (natural red icon color). */
    private fun setSeverityIcon(view: ImageView, level: Int, levelOneColorRes: Int) {
        view.alpha = if (level > 0) 1f else INACTIVE_ICON_ALPHA
        view.colorFilter = if (level == 1) {
            PorterDuffColorFilter(ContextCompat.getColor(this, levelOneColorRes), PorterDuff.Mode.SRC_IN)
        } else {
            null
        }
    }

    companion object {
        private const val TAG = "BTReceiver"
        private const val INACTIVE_ICON_ALPHA = 0.2f
    }
}
