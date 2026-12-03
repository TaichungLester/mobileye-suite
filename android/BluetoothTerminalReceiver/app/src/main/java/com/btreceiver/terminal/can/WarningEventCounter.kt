package com.btreceiver.terminal.can

import com.btreceiver.terminal.model.MobileyeWarningState
import com.btreceiver.terminal.model.WarningStats

/**
 * Counts distinct warning *episodes*, not raw samples: [MobileyeWarningState]
 * is re-derived on every incoming CAN frame (often several times a second
 * while a warning is active), so naively counting every sample where a
 * warning is "on" would wildly over-count a single sustained event.
 *
 * Two thresholds control how samples are grouped into episodes, both
 * adjustable at runtime via [setThresholds]:
 *  - [mergeGapMs]: two active detections of the same warning are merged into
 *    one episode if they are no more than this far apart. A warning that
 *    keeps re-triggering faster than this never starts a new count.
 *  - [continuousCapMs]: if a single episode (via the merging above) keeps
 *    going continuously for longer than this, it is closed out and a new
 *    episode - a new count - starts from that point, even though the
 *    warning never actually went inactive. This keeps a warning that stays
 *    lit for a very long time from being silently counted as "just one".
 */
class WarningEventCounter(
    private var mergeGapMs: Long = DEFAULT_MERGE_GAP_MS,
    private var continuousCapMs: Long = DEFAULT_CONTINUOUS_CAP_MS,
) {

    private data class Episode(val startedAtMs: Long, val lastActiveAtMs: Long)

    private val episodes = HashMap<Signal, Episode>()
    private var stats = WarningStats()

    fun setThresholds(mergeGapMs: Long, continuousCapMs: Long) {
        this.mergeGapMs = mergeGapMs
        this.continuousCapMs = continuousCapMs
    }

    fun update(state: MobileyeWarningState, nowMs: Long = System.currentTimeMillis()): WarningStats {
        for (signal in Signal.entries) {
            if (!signal.isActive(state)) continue

            val existing = episodes[signal]
            val gapExceeded = existing == null || (nowMs - existing.lastActiveAtMs) > mergeGapMs
            val capExceeded = existing != null && (nowMs - existing.startedAtMs) > continuousCapMs
            val isNewEpisode = gapExceeded || capExceeded

            episodes[signal] = if (isNewEpisode) {
                Episode(startedAtMs = nowMs, lastActiveAtMs = nowMs)
            } else {
                existing!!.copy(lastActiveAtMs = nowMs)
            }
            if (isNewEpisode) {
                stats = signal.increment(stats)
            }
        }
        return stats
    }

    fun reset() {
        episodes.clear()
        stats = WarningStats()
    }

    private enum class Signal {
        FCW, LDW_LEFT, LDW_RIGHT, HEADWAY,

        // Each pedestrian camera reports one severity level (0/1/2) but DZ
        // (danger zone, level 1) and PCW (collision warning, level 2) are
        // tracked as separate episode streams, since they're different
        // events worth counting separately even though the same signal
        // can never be at both levels at once.
        PEDESTRIAN_FRONT_DZ, PEDESTRIAN_FRONT_PCW,
        PCW_FRONT_SIDE_DZ, PCW_FRONT_SIDE_PCW,
        PCW_REAR_LEFT_DZ, PCW_REAR_LEFT_PCW,
        PCW_REAR_RIGHT_DZ, PCW_REAR_RIGHT_PCW;

        /** Matches the same "is this warning currently on" definition the dashboard icons use. */
        fun isActive(s: MobileyeWarningState): Boolean = when (this) {
            FCW -> s.fcw
            LDW_LEFT -> s.ldwLeft
            LDW_RIGHT -> s.ldwRight
            // Headway level 1 is just the informational "safe distance" green
            // car, not a warning; only level 2 ("too close", red) counts.
            HEADWAY -> s.headwayLevel == 2
            PEDESTRIAN_FRONT_DZ -> s.pedestrianFront == 1
            PEDESTRIAN_FRONT_PCW -> s.pedestrianFront == 2
            PCW_FRONT_SIDE_DZ -> s.pcwFrontSide == 1
            PCW_FRONT_SIDE_PCW -> s.pcwFrontSide == 2
            PCW_REAR_LEFT_DZ -> s.pcwRearLeft == 1
            PCW_REAR_LEFT_PCW -> s.pcwRearLeft == 2
            PCW_REAR_RIGHT_DZ -> s.pcwRearRight == 1
            PCW_REAR_RIGHT_PCW -> s.pcwRearRight == 2
        }

        fun increment(stats: WarningStats): WarningStats = when (this) {
            FCW -> stats.copy(fcw = stats.fcw + 1)
            LDW_LEFT -> stats.copy(ldwLeft = stats.ldwLeft + 1)
            LDW_RIGHT -> stats.copy(ldwRight = stats.ldwRight + 1)
            HEADWAY -> stats.copy(headway = stats.headway + 1)
            PEDESTRIAN_FRONT_DZ -> stats.copy(pedestrianFrontDz = stats.pedestrianFrontDz + 1)
            PEDESTRIAN_FRONT_PCW -> stats.copy(pedestrianFrontPcw = stats.pedestrianFrontPcw + 1)
            PCW_FRONT_SIDE_DZ -> stats.copy(pcwFrontSideDz = stats.pcwFrontSideDz + 1)
            PCW_FRONT_SIDE_PCW -> stats.copy(pcwFrontSidePcw = stats.pcwFrontSidePcw + 1)
            PCW_REAR_LEFT_DZ -> stats.copy(pcwRearLeftDz = stats.pcwRearLeftDz + 1)
            PCW_REAR_LEFT_PCW -> stats.copy(pcwRearLeftPcw = stats.pcwRearLeftPcw + 1)
            PCW_REAR_RIGHT_DZ -> stats.copy(pcwRearRightDz = stats.pcwRearRightDz + 1)
            PCW_REAR_RIGHT_PCW -> stats.copy(pcwRearRightPcw = stats.pcwRearRightPcw + 1)
        }
    }

    companion object {
        const val DEFAULT_MERGE_GAP_MS = 500L
        const val DEFAULT_CONTINUOUS_CAP_MS = 5000L
    }
}
