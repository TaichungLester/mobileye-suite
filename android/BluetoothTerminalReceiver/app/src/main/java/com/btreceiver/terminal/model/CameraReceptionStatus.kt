package com.btreceiver.terminal.model

/**
 * Whether a [com.btreceiver.terminal.can.DecodedFrame.FrameCamera] frame has
 * been seen recently for each side/rear camera CAN ID - independent of the
 * decoded warning *values* in [MobileyeWarningState], which only ever show
 * the last known value and don't reveal whether that camera stopped sending
 * altogether (e.g. only 2 of 3 cameras wired up in a test rig).
 */
data class CameraReceptionStatus(
    /** CAN 0x610 */
    val rearLeftReceived: Boolean = false,
    /** CAN 0x620 */
    val rearRightReceived: Boolean = false,
    /** CAN 0x630 */
    val frontSideReceived: Boolean = false,
)
