package com.btreceiver.terminal.can

import com.btreceiver.terminal.model.MobileyeWarningState

/** Merges one decoded interpreter frame into the latest known warning state. */
fun MobileyeWarningState.applyFrame(frame: DecodedFrame): MobileyeWarningState = when (frame) {
    is DecodedFrame.Frame700 -> copy(
        ldwLeft = frame.leftLdwOn,
        ldwRight = frame.rightLdwOn,
        fcw = frame.fcwOn,
        headwayLevel = frame.headwayWarningLevel,
        headwaySeconds = frame.headwayMeasureTenths / 10.0,
        pedestrianFront = when {
            frame.pedsFcw -> 2
            frame.pedsInDz -> 1
            else -> 0
        },
        tamperAlert = frame.tamperAlert,
        failsafe = frame.failsafe,
        maintenance = frame.maintenance,
        errorPresent = !frame.noError,
    )

    is DecodedFrame.Frame760 -> copy(
        speedKmh = if (frame.speedAvailable) frame.speedKmh else null,
        leftSignal = frame.leftSignal,
        rightSignal = frame.rightSignal,
    )

    is DecodedFrame.FrameCamera -> {
        // Collision warning outranks a mere danger-zone presence.
        val level = when {
            frame.pedsFcw -> 2
            frame.pedsInDz -> 1
            else -> 0
        }
        when (frame.camera) {
            Camera.REAR_LEFT -> copy(pcwRearLeft = level)
            Camera.REAR_RIGHT -> copy(pcwRearRight = level)
            Camera.FRONT_SIDE -> copy(pcwFrontSide = level)
        }
    }
}
