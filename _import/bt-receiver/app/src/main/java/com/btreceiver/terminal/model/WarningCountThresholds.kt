package com.btreceiver.terminal.model

import com.btreceiver.terminal.can.WarningEventCounter

/** User-adjustable thresholds for [WarningEventCounter], in seconds for display. */
data class WarningCountThresholds(
    val mergeGapSeconds: Double = WarningEventCounter.DEFAULT_MERGE_GAP_MS / 1000.0,
    val continuousCapSeconds: Double = WarningEventCounter.DEFAULT_CONTINUOUS_CAP_MS / 1000.0,
)
