/* Spektrafilm — screen-off export CPU lifetime. GPLv3. */
package com.spectrafilm.app

import android.content.Context
import android.os.PowerManager
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

// A platform timeout bounds an orphaned lock; renewal supports long batch exports.
internal const val EXPORT_CPU_TIMEOUT_MS = 10L * 60L * 1000L
internal const val EXPORT_CPU_RENEW_MS = 3L * 60L * 1000L

internal interface ExportCpuLease : AutoCloseable {
    fun renew()
}

/** Keeps the CPU running while the display is off. Never asks the display to stay on. */
internal class ExportWakeLockLease private constructor(
    private val wakeLock: PowerManager.WakeLock,
) : ExportCpuLease {
    private var closed = false

    @Synchronized override fun renew() {
        if (closed) return
        try {
            // Non-reference-counted acquisition refreshes the timeout rather than
            // accumulating holds that would need one release for every renewal.
            wakeLock.acquire(EXPORT_CPU_TIMEOUT_MS)
        } catch (failure: RuntimeException) {
            Diag.w("export CPU wake lock unavailable: ${failure.javaClass.simpleName}")
        }
    }

    @Synchronized override fun close() {
        if (closed) return
        closed = true
        try {
            // The platform may already have released it at the safety timeout.
            if (wakeLock.isHeld) wakeLock.release()
        } catch (failure: RuntimeException) {
            Diag.w("export CPU wake lock release failed: ${failure.javaClass.simpleName}")
        }
    }

    companion object {
        fun acquire(context: Context): ExportCpuLease = try {
            val power = context.applicationContext.getSystemService(PowerManager::class.java)
            if (power == null) {
                Diag.w("export CPU wake lock unavailable: no PowerManager")
                NoExportCpuLease
            } else {
                val lock = power.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "Spektrafilm:Export")
                lock.setReferenceCounted(false)
                ExportWakeLockLease(lock).also { it.renew() }
            }
        } catch (failure: RuntimeException) {
            // Foreground service/runtime still export if an OEM refuses the lock.
            Diag.w("export CPU wake lock creation failed: ${failure.javaClass.simpleName}")
            NoExportCpuLease
        }
    }
}

private object NoExportCpuLease : ExportCpuLease {
    override fun renew() = Unit
    override fun close() = Unit
}

/**
 * Owns an already-acquired lease until the actual work completes, including cancellation
 * before dispatch. Neither Activity STOP nor Service destruction owns this lease. Every
 * run has its own token, so old completion cannot release a newer export's CPU protection.
 */
internal fun launchAwakeExport(
    scope: CoroutineScope,
    lease: ExportCpuLease,
    renewEveryMillis: Long = EXPORT_CPU_RENEW_MS,
    work: suspend () -> Unit,
): Job {
    fun release() {
        runCatching { lease.close() }
            .onFailure { Diag.w("export CPU lease cleanup failed: ${it.javaClass.simpleName}") }
    }
    try {
        require(renewEveryMillis > 0)
        val job = scope.launch {
            coroutineScope {
                val renewer = launch {
                    while (isActive) {
                        delay(renewEveryMillis)
                        runCatching { lease.renew() }
                            .onFailure { Diag.w("export CPU lease renewal failed: ${it.javaClass.simpleName}") }
                    }
                }
                try {
                    work()
                } finally {
                    renewer.cancel()
                }
            }
        }
        job.invokeOnCompletion { release() }
        return job
    } catch (failure: Throwable) {
        release()
        throw failure
    }
}
