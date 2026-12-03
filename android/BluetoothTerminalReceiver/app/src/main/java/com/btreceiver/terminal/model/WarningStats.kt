package com.btreceiver.terminal.model

/**
 * Debounced occurrence counts for each Mobileye warning signal - see
 * [com.btreceiver.terminal.can.WarningEventCounter]. Each pedestrian camera
 * (front/front-side/rear-left/rear-right) reports two severities that are
 * tracked as independent episode streams: DZ (danger zone, level 1) and
 * PCW (pedestrian collision warning / imminent risk, level 2).
 */
data class WarningStats(
    val fcw: Int = 0,
    val ldwLeft: Int = 0,
    val ldwRight: Int = 0,
    val headway: Int = 0,
    val pedestrianFrontDz: Int = 0,
    val pedestrianFrontPcw: Int = 0,
    val pcwFrontSideDz: Int = 0,
    val pcwFrontSidePcw: Int = 0,
    val pcwRearLeftDz: Int = 0,
    val pcwRearLeftPcw: Int = 0,
    val pcwRearRightDz: Int = 0,
    val pcwRearRightPcw: Int = 0,
) {
    val total: Int
        get() = fcw + ldwLeft + ldwRight + headway +
            pedestrianFrontDz + pedestrianFrontPcw +
            pcwFrontSideDz + pcwFrontSidePcw +
            pcwRearLeftDz + pcwRearLeftPcw +
            pcwRearRightDz + pcwRearRightPcw
}
