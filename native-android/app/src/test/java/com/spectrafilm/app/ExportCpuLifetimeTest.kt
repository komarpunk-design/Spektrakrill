package com.spectrafilm.app

import java.util.concurrent.atomic.AtomicInteger
import kotlin.coroutines.CoroutineContext
import kotlinx.coroutines.*
import org.junit.Assert.*
import org.junit.Test

class ExportCpuLifetimeTest {
    private class Lease : ExportCpuLease {
        val renewals = AtomicInteger()
        val releases = AtomicInteger()
        val renewed = CompletableDeferred<Unit>()
        override fun renew() { renewals.incrementAndGet(); renewed.complete(Unit) }
        override fun close() { releases.incrementAndGet() }
    }

    @Test fun successfulWorkReleasesBeforeAnyUiClaimsTheResult() = runBlocking {
        val lease = Lease()
        var worked = false
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined)
        try {
            val job = launchAwakeExport(scope, lease) { assertEquals(0, lease.releases.get()); worked = true }
            job.join()
            assertTrue(worked)
            assertEquals(1, lease.releases.get())
        } finally { scope.cancel() }
    }

    @Test fun failedWorkDoesNotLeakCpuProtection() = runBlocking {
        val lease = Lease()
        val observed = CompletableDeferred<Throwable>()
        val failure = IllegalStateException("encoder failed")
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined + CoroutineExceptionHandler { _, e -> observed.complete(e) })
        try {
            val job = launchAwakeExport(scope, lease) { throw failure }
            job.join()
            // Coroutine stack-trace recovery may copy the exception object.
            val reported = withTimeout(5000) { observed.await() }
            assertEquals(failure.javaClass, reported.javaClass)
            assertEquals(failure.message, reported.message)
            assertEquals(1, lease.releases.get())
        } finally { scope.cancel() }
    }

    @Test fun cancellationReleasesAfterCleanupAndStopsRenewals() = runBlocking {
        val lease = Lease()
        var cleaned = false
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined)
        try {
            val job = launchAwakeExport(scope, lease, renewEveryMillis = 1) {
                try { awaitCancellation() } finally { assertEquals(0, lease.releases.get()); cleaned = true }
            }
            withTimeout(5000) { lease.renewed.await() }
            job.cancelAndJoin()
            assertTrue(cleaned)
            assertEquals(1, lease.releases.get())
            val renewals = lease.renewals.get()
            delay(10)
            assertEquals(renewals, lease.renewals.get())
        } finally { scope.cancel() }
    }

    @Test fun cancellationBeforeDispatchStillReleasesWithoutStartingWork() = runBlocking {
        val queue = ArrayDeque<Runnable>()
        val dispatcher = object : CoroutineDispatcher() {
            override fun dispatch(context: CoroutineContext, block: Runnable) { queue.addLast(block) }
        }
        val scope = CoroutineScope(SupervisorJob() + dispatcher)
        val lease = Lease()
        var worked = false
        try {
            val job = launchAwakeExport(scope, lease) { worked = true }
            job.cancel()
            while (queue.isNotEmpty()) queue.removeFirst().run()
            job.join()
            assertFalse(worked)
            assertEquals(1, lease.releases.get())
        } finally { scope.cancel() }
    }

    @Test fun longBatchRenewsUntilAllWorkCompletes() = runBlocking {
        val lease = Lease()
        val finish = CompletableDeferred<Unit>()
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined)
        try {
            val job = launchAwakeExport(scope, lease, renewEveryMillis = 1) { finish.await() }
            withTimeout(5000) { lease.renewed.await() }
            assertEquals(0, lease.releases.get())
            assertFalse(job.isCompleted)
            finish.complete(Unit)
            job.join()
            assertEquals(1, lease.releases.get())
        } finally { scope.cancel() }
    }

    @Test fun completingAnOlderExportCannotReleaseANewerLease() = runBlocking {
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined)
        val old = Lease(); val next = Lease()
        val finishOld = CompletableDeferred<Unit>(); val finishNext = CompletableDeferred<Unit>()
        try {
            val oldJob = launchAwakeExport(scope, old) { finishOld.await() }
            val newJob = launchAwakeExport(scope, next) { finishNext.await() }
            finishOld.complete(Unit); oldJob.join()
            assertEquals(1, old.releases.get()); assertEquals(0, next.releases.get())
            finishNext.complete(Unit); newJob.join()
            assertEquals(1, next.releases.get())
        } finally { scope.cancel() }
    }
}
