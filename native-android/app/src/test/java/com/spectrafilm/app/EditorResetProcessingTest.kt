package com.spectrafilm.app

import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class EditorResetProcessingTest {
    private val settings get() = AppSettings.from(RuntimeEnvironment.getApplication())
    private val profiles = listOf("kodak_portra_400", "kodak_portra_endura")

    @Test fun resetsAllSerializedToolsAndRotationAndCanUndoAndRedoImmediately() {
        val session = EditorSession(document = null, rotationDegrees = 0)
        Recipes.resetToDefaults(session.params, settings, profiles)
        val initial = session.snapshot()
        session.settle()
        session.params.exposureCompensationEv = 2.3f
        session.params.rawTemperature = 4200f
        session.params.chooseScanReceiver("negpy-pakon")
        session.params.setLab("outputModel.cyan", .3)
        session.params.setLab("frame.style", "135")
        session.rotation.value = SourceRotation.fromDegrees(90)
        val edited = session.snapshot() // deliberately no settle before reset
        assertNotEquals(initial, edited)
        assertTrue(session.resetProcessing(settings, profiles))
        assertEquals(initial, session.snapshot())
        assertFalse("settle must not add another reset step", session.settle())
        assertEquals(edited, session.undo())
        assertEquals(edited, session.snapshot())
        assertEquals(initial, session.redo())
        assertEquals(initial, session.snapshot())
    }

    @Test fun keepsEarlierHistoryAndDoesNotRecordNoOpReset() {
        val session = EditorSession(document = null, rotationDegrees = 0)
        Recipes.resetToDefaults(session.params, settings, profiles)
        session.settle()
        val initial = session.snapshot()
        assertFalse(session.resetProcessing(settings, profiles))
        assertFalse(session.history.canUndo)
        session.params.exposureCompensationEv = 1f
        session.settle()
        val firstEdit = session.snapshot()
        session.params.exposureCompensationEv = 2f
        val latest = session.snapshot()
        session.resetProcessing(settings, profiles)
        assertEquals(latest, session.undo())
        assertEquals(firstEdit, session.undo()) // pending drag keeps its previous settled value
        assertEquals(initial, session.undo())
        assertFalse(session.history.canUndo)
    }
}
