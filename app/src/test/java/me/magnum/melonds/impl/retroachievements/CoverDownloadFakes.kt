package me.magnum.melonds.impl.retroachievements

import android.app.PendingIntent
import androidx.lifecycle.LiveData
import androidx.work.Configuration
import androidx.work.ExistingPeriodicWorkPolicy
import androidx.work.ExistingWorkPolicy
import androidx.work.OneTimeWorkRequest
import androidx.work.OpenWorkManager
import androidx.work.Operation
import androidx.work.PeriodicWorkRequest
import androidx.work.WorkContinuation
import androidx.work.WorkInfo
import androidx.work.WorkManager.UpdateResult
import androidx.work.WorkQuery
import androidx.work.WorkRequest
import com.google.common.util.concurrent.ListenableFuture
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.flowOf
import me.magnum.melonds.domain.repositories.SettingsRepository
import java.lang.reflect.Proxy
import java.util.UUID

/** A [T] whose methods do what [answers] has under their names; any other call fails the test. */
inline fun <reified T : Any> fakeOf(answers: Map<String, (Array<out Any?>) -> Any?> = emptyMap()): T {
    return Proxy.newProxyInstance(T::class.java.classLoader, arrayOf(T::class.java)) { _, method, args ->
        val answer = answers[method.name] ?: throw AssertionError("${T::class.java.simpleName}.${method.name} was called")
        answer(args ?: emptyArray())
    } as T
}

/** Settings with nothing but the player's [answer] about downloading covers. */
fun coverSettings(answer: MutableStateFlow<Boolean?>): SettingsRepository = fakeOf(
    mapOf(
        "getCoverDownloadAnswer" to { answer.value },
        "observeCoverDownloadAnswer" to { answer },
        "setCoverDownloadAnswer" to { args ->
            answer.value = args[0] as Boolean
            Unit
        },
    ),
)

/** Remembers the unique work it is asked to queue and cancel. */
class FakeWorkManager : OpenWorkManager() {
    val enqueued = mutableListOf<ExistingWorkPolicy>()
    var cancelCount = 0

    private val operation: Operation = fakeOf()

    override fun enqueueUniqueWork(uniqueWorkName: String, existingWorkPolicy: ExistingWorkPolicy, requests: List<OneTimeWorkRequest>): Operation {
        enqueued += existingWorkPolicy
        return operation
    }

    override fun cancelUniqueWork(uniqueWorkName: String): Operation {
        cancelCount++
        return operation
    }

    override fun getWorkInfosForUniqueWorkFlow(uniqueWorkName: String): Flow<List<WorkInfo>> = flowOf(emptyList())

    override val configuration: Configuration get() = unused()
    override fun enqueue(requests: List<WorkRequest>): Operation = unused()
    override fun beginWith(requests: List<OneTimeWorkRequest>): WorkContinuation = unused()
    override fun beginUniqueWork(uniqueWorkName: String, existingWorkPolicy: ExistingWorkPolicy, requests: List<OneTimeWorkRequest>): WorkContinuation = unused()
    override fun enqueueUniquePeriodicWork(uniqueWorkName: String, existingPeriodicWorkPolicy: ExistingPeriodicWorkPolicy, request: PeriodicWorkRequest): Operation = unused()
    override fun cancelWorkById(id: UUID): Operation = unused()
    override fun cancelAllWorkByTag(tag: String): Operation = unused()
    override fun cancelAllWork(): Operation = unused()
    override fun createCancelPendingIntent(id: UUID): PendingIntent = unused()
    override fun pruneWork(): Operation = unused()
    override fun getLastCancelAllTimeMillisLiveData(): LiveData<Long> = unused()
    override fun getLastCancelAllTimeMillis(): ListenableFuture<Long> = unused()
    override fun getWorkInfoByIdLiveData(id: UUID): LiveData<WorkInfo?> = unused()
    override fun getWorkInfoByIdFlow(id: UUID): Flow<WorkInfo?> = unused()
    override fun getWorkInfoById(id: UUID): ListenableFuture<WorkInfo?> = unused()
    override fun getWorkInfosByTagLiveData(tag: String): LiveData<List<WorkInfo>> = unused()
    override fun getWorkInfosByTagFlow(tag: String): Flow<List<WorkInfo>> = unused()
    override fun getWorkInfosByTag(tag: String): ListenableFuture<List<WorkInfo>> = unused()
    override fun getWorkInfosForUniqueWorkLiveData(uniqueWorkName: String): LiveData<List<WorkInfo>> = unused()
    override fun getWorkInfosForUniqueWork(uniqueWorkName: String): ListenableFuture<List<WorkInfo>> = unused()
    override fun getWorkInfosLiveData(workQuery: WorkQuery): LiveData<List<WorkInfo>> = unused()
    override fun getWorkInfosFlow(workQuery: WorkQuery): Flow<List<WorkInfo>> = unused()
    override fun getWorkInfos(workQuery: WorkQuery): ListenableFuture<List<WorkInfo>> = unused()
    override fun updateWork(request: WorkRequest): ListenableFuture<UpdateResult> = unused()

    private fun unused(): Nothing = throw AssertionError("Not used")
}
