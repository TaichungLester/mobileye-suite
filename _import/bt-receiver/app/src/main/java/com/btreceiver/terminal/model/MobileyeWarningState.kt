package com.btreceiver.terminal.model

/**
 * Latest known state of the Mobileye warnings/signals this app cares about,
 * decoded from ADAS Mobile Interpreter frames (0xE0/0xE1/0xE7 -> CAN IDs
 * 0x700, 0x760, 0x610/0x620/0x630). Each field simply holds the most recent
 * value seen for that signal; there is no "staleness" tracking - if the
 * Bluetooth source stops sending, the last received value keeps being shown.
 */
data class MobileyeWarningState(
    // From CAN 0x700 (interpreter response 0xE0)
    val ldwLeft: Boolean = false,
    val ldwRight: Boolean = false,
    val fcw: Boolean = false,
    /** 0 = no CIPV, 1 = safe distance (green car), 2 = too close (red car). */
    val headwayLevel: Int = 0,
    /** Headway distance in seconds, e.g. 2.5. Only meaningful when [headwayLevel] > 0. */
    val headwaySeconds: Double = 0.0,
    /** Pedestrian, main (front) camera. 0 = clear, 1 = in danger zone (green), 2 = collision warning (red). */
    val pedestrianFront: Int = 0,
    val tamperAlert: Boolean = false,
    val failsafe: Boolean = false,
    val maintenance: Boolean = false,
    val errorPresent: Boolean = false,

    // From CAN 0x760 (interpreter response 0xE1)
    val speedKmh: Int? = null,
    val leftSignal: Boolean = false,
    val rightSignal: Boolean = false,

    // From CAN 0x610/0x620/0x630 (interpreter response 0xE7), side/rear blind-spot
    // cameras. Per the Shield manual: 0 = clear, 1 = object in danger zone
    // (orange LED), 2 = pedestrian collision warning / imminent risk (red LED).
    val pcwRearLeft: Int = 0,
    val pcwRearRight: Int = 0,
    val pcwFrontSide: Int = 0,
)
