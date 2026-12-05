package com.spectrafilm.app

import android.content.Context
import android.os.Looper
import android.os.PowerManager
import java.time.Duration
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowPowerManager

@RunWith(RobolectricTestRunner::class)
@Config(sdk=[35])
class ExportWakeLockTest {
    private val context: Context get() = RuntimeEnvironment.getApplication()

    @Test fun screenOffDoesNotDropTheLeaseAndOneReleaseBalancesRepeatedRenewals() {
        val power = context.getSystemService(PowerManager::class.java)
        val lease = ExportWakeLockLease.acquire(context)
        val lock = ShadowPowerManager.getLatestWakeLock()
        assertTrue(lock.isHeld)
        assertFalse(shadowOf(lock).isReferenceCounted)
        shadowOf(power).setIsInteractive(false)
        assertFalse(power.isInteractive)
        lease.renew(); lease.renew()
        assertTrue(lock.isHeld)
        lease.close()
        assertFalse(lock.isHeld)
        lease.close(); lease.renew()
        assertFalse("closed work cannot reacquire the CPU", lock.isHeld)
    }

    @Test fun abandonedLockExpiresAndLateCleanupIsSafe() {
        val lease = ExportWakeLockLease.acquire(context)
        val lock = ShadowPowerManager.getLatestWakeLock()
        shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(EXPORT_CPU_TIMEOUT_MS + 1))
        assertFalse("an orphaned export must not hold the CPU forever", lock.isHeld)
        lease.close(); lease.renew()
        assertFalse(lock.isHeld)
    }

    @Test fun renewingBeforeExpiryExtendsProtectionButFinishingReleasesIt() {
        val lease = ExportWakeLockLease.acquire(context)
        val lock = ShadowPowerManager.getLatestWakeLock()
        shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(EXPORT_CPU_TIMEOUT_MS - 1000))
        assertTrue(lock.isHeld)
        lease.renew()
        shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(2000))
        assertTrue("renewal must extend past the original timeout", lock.isHeld)
        lease.close()
        assertFalse(lock.isHeld)
    }
}
