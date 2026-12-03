package com.btreceiver.terminal.model

/**
 * Represents the lifecycle of a Bluetooth Classic RFCOMM connection to a
 * single remote device.
 */
sealed class ConnectionState {

    object Disconnected : ConnectionState()

    data class Connecting(val deviceName: String, val deviceAddress: String) : ConnectionState()

    data class Connected(val deviceName: String, val deviceAddress: String) : ConnectionState()

    data class ConnectionLost(val deviceName: String, val deviceAddress: String) : ConnectionState()

    data class Failed(val deviceName: String, val deviceAddress: String, val reason: String) :
        ConnectionState()
}
