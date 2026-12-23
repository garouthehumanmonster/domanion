#include "job_system.hpp"

namespace ron {

static thread_local u32 tls_worker_index = 0;

JobSystem::JobSystem() noexcept {
#if defined(_WIN32)
    InitializeSRWLock(&wake_lock_);
    InitializeConditionVariable(&wake_cv_);
    InitializeSRWLock(&done_lock_);
    InitializeConditionVariable(&done_cv_);
#endif
}

JobSystem::~JobSystem() noexcept {
    shutdown();
}

Result<void> JobSystem::init(u32 requested_workers, EngineMemory* engine_mem) noexcept {
    if (engine_mem == nullptr) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    RON_ALWAYS_ASSERT(requested_workers <= MAX_WORKER_THREADS, "requested workers <= MAX_WORKER_THREADS");
    engine_mem_ = engine_mem;

    u32 workers = requested_workers;
    if (workers == 0) {
#if defined(_WIN32)
        SYSTEM_INFO sys_info;
        GetSystemInfo(&sys_info);
        workers = sys_info.dwNumberOfProcessors;
#else
        long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
        workers = (ncpu > 0) ? static_cast<u32>(ncpu) : 1u;
#endif
    }
    worker_count_ = std::clamp(workers, 1u, MAX_WORKER_THREADS);

    deques_ = engine_mem->permanent.alloc<WorkStealingDeque>(worker_count_);
    if (deques_ == nullptr) {
        return Result<void>::err(ErrorCode::OutOfMemory);
    }
    for (u32 i = 0; i < worker_count_; ++i) {
        new (&deques_[i]) WorkStealingDeque();
    }

    tls_worker_index = 0;
    shutdown_.store(false, std::memory_order_release);
    approx_queued_jobs_.store(0, std::memory_order_relaxed);

    if (worker_count_ > 1) {
#if defined(_WIN32)
        HANDLE startup_events[MAX_WORKER_THREADS]{};
        for (u32 i = 1; i < worker_count_; ++i) {
            startup_events[i] = CreateEventA(nullptr, TRUE, FALSE, nullptr);
            worker_contexts_[i].sys = this;
            worker_contexts_[i].worker_idx = i;
            worker_contexts_[i].startup_event = startup_events[i];

            uintptr_t handle = _beginthreadex(
                nullptr,
                2 * 1024 * 1024,
                &JobSystem::worker_thread_main,
                &worker_contexts_[i],
                0,
                nullptr
            );

            if (!handle) {
                shutdown_.store(true, std::memory_order_release);
                for (u32 j = 1; j < i; ++j) {
                    if (thread_handles_[j]) {
                        WaitForSingleObject(thread_handles_[j], INFINITE);
                        CloseHandle(thread_handles_[j]);
                        thread_handles_[j] = nullptr;
                    }
                }
                for (u32 j = 1; j <= i; ++j) {
                    if (startup_events[j]) CloseHandle(startup_events[j]);
                }
                return Result<void>::err(ErrorCode::IoError);
            }
            thread_handles_[i] = reinterpret_cast<HANDLE>(handle);
        }

        for (u32 i = 1; i < worker_count_; ++i) {
            WaitForSingleObject(startup_events[i], INFINITE);
            CloseHandle(startup_events[i]);
            worker_contexts_[i].startup_event = nullptr;
        }
#else
        std::atomic<bool> startup_flags[MAX_WORKER_THREADS]{};
        for (u32 i = 1; i < worker_count_; ++i) {
            startup_flags[i].store(false, std::memory_order_relaxed);
            worker_contexts_[i].sys = this;
            worker_contexts_[i].worker_idx = i;
            worker_contexts_[i].startup_flag = &startup_flags[i];
            thread_started_[i] = false;
            if (pthread_create(&thread_handles_[i], nullptr, &JobSystem::worker_thread_main, &worker_contexts_[i]) != 0) {
                shutdown_.store(true, std::memory_order_release);
                for (u32 j = 1; j < i; ++j) {
                    if (thread_started_[j]) {
                        pthread_join(thread_handles_[j], nullptr);
                        thread_started_[j] = false;
                    }
                }
                return Result<void>::err(ErrorCode::IoError);
            }
            thread_started_[i] = true;
        }
        for (u32 i = 1; i < worker_count_; ++i) {
            while (!startup_flags[i].load(std::memory_order_acquire)) {
                _mm_pause();
            }
            worker_contexts_[i].startup_flag = nullptr;
        }
#endif
    }

    return Result<void>::ok();
}

void JobSystem::shutdown() noexcept {
    if (shutdown_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

#if defined(_WIN32)
    AcquireSRWLockExclusive(&wake_lock_);
    ReleaseSRWLockExclusive(&wake_lock_);
    WakeAllConditionVariable(&wake_cv_);

    AcquireSRWLockExclusive(&done_lock_);
    ReleaseSRWLockExclusive(&done_lock_);
    WakeAllConditionVariable(&done_cv_);

    for (u32 i = 1; i < worker_count_; ++i) {
        if (thread_handles_[i]) {
            WaitForSingleObject(thread_handles_[i], INFINITE);
            CloseHandle(thread_handles_[i]);
            thread_handles_[i] = nullptr;
        }
    }
#else
    pthread_mutex_lock(&wake_lock_);
    pthread_mutex_unlock(&wake_lock_);
    pthread_cond_broadcast(&wake_cv_);

    pthread_mutex_lock(&done_lock_);
    pthread_mutex_unlock(&done_lock_);
    pthread_cond_broadcast(&done_cv_);

    for (u32 i = 1; i < worker_count_; ++i) {
        if (thread_started_[i]) {
            pthread_join(thread_handles_[i], nullptr);
            thread_started_[i] = false;
        }
    }
#endif
    worker_count_ = 1;
}

u32 JobSystem::current_worker_index() const noexcept {
    return tls_worker_index;
}

MemoryArena& JobSystem::current_scratch_arena() noexcept {
    RON_ALWAYS_ASSERT(engine_mem_ != nullptr, "EngineMemory must not be null");
    return engine_mem_->worker_scratch[current_worker_index()];
}

void JobSystem::reset_all_scratch_arenas() noexcept {
    RON_ALWAYS_ASSERT(engine_mem_ != nullptr, "EngineMemory must not be null");
    for (u32 i = 0; i < worker_count_; ++i) {
        engine_mem_->worker_scratch[i].reset(false);
    }
}

void JobSystem::decrement_counter(JobCounter& counter) noexcept {
    if (counter.pending.fetch_sub(1, std::memory_order_acq_rel) == 1) {
#if defined(_WIN32)
        AcquireSRWLockExclusive(&done_lock_);
        ReleaseSRWLockExclusive(&done_lock_);
        WakeAllConditionVariable(&done_cv_);
#else
        pthread_mutex_lock(&done_lock_);
        pthread_mutex_unlock(&done_lock_);
        pthread_cond_broadcast(&done_cv_);
#endif
    }
}

bool JobSystem::execute_one_available_job(u32 my_idx) noexcept {
    Job job;
    if (deques_[my_idx].pop_bottom(job)) {
        approx_queued_jobs_.fetch_sub(1, std::memory_order_relaxed);
        job.fn(job.payload, my_idx);
        if (job.counter != nullptr) {
            decrement_counter(*job.counter);
        }
        return true;
    }

    for (u32 offset = 1; offset < worker_count_; ++offset) {
        const u32 victim = (my_idx + offset) % worker_count_;
        if (deques_[victim].try_steal_top(job)) {
            approx_queued_jobs_.fetch_sub(1, std::memory_order_relaxed);
            job.fn(job.payload, my_idx);
            if (job.counter != nullptr) {
                decrement_counter(*job.counter);
            }
            return true;
        }
    }

    return false;
}

void JobSystem::wait(JobCounter& counter) noexcept {
    const u32 my_idx = current_worker_index();

    while (counter.pending.load(std::memory_order_acquire) > 0) {
        if (execute_one_available_job(my_idx)) {
            continue;
        }
        for (int spin = 0; spin < 64; ++spin) {
            if (counter.pending.load(std::memory_order_acquire) <= 0) break;
            if (approx_queued_jobs_.load(std::memory_order_relaxed) > 0) break;
            _mm_pause();
        }
        if (counter.pending.load(std::memory_order_acquire) <= 0) break;

        if (approx_queued_jobs_.load(std::memory_order_acquire) == 0) {
#if defined(_WIN32)
            AcquireSRWLockExclusive(&done_lock_);
            if (counter.pending.load(std::memory_order_acquire) > 0 &&
                approx_queued_jobs_.load(std::memory_order_relaxed) == 0) {
                SleepConditionVariableSRW(&done_cv_, &done_lock_, 1, 0);
            }
            ReleaseSRWLockExclusive(&done_lock_);
#else
            pthread_mutex_lock(&done_lock_);
            if (counter.pending.load(std::memory_order_acquire) > 0 &&
                approx_queued_jobs_.load(std::memory_order_relaxed) == 0) {
                struct timespec ts{};
                clock_gettime(CLOCK_REALTIME, &ts);
                ts.tv_nsec += 1'000'000L;
                if (ts.tv_nsec >= 1'000'000'000L) { ts.tv_sec += 1; ts.tv_nsec -= 1'000'000'000L; }
                pthread_cond_timedwait(&done_cv_, &done_lock_, &ts);
            }
            pthread_mutex_unlock(&done_lock_);
#endif
        }
    }
}

#if defined(_WIN32)
unsigned __stdcall JobSystem::worker_thread_main(void* user_data) {
#else
void* JobSystem::worker_thread_main(void* user_data) {
#endif
    auto* ctx = static_cast<WorkerContext*>(user_data);
    tls_worker_index = ctx->worker_idx;
    JobSystem* sys = ctx->sys;
    const u32 wid = ctx->worker_idx;

#if defined(_WIN32)
    if (ctx->startup_event) {
        SetEvent(ctx->startup_event);
    }
#else
    if (ctx->startup_flag) {
        ctx->startup_flag->store(true, std::memory_order_release);
    }
#endif

    while (!sys->shutdown_.load(std::memory_order_acquire)) {
        if (sys->execute_one_available_job(wid)) {
            continue;
        }
        for (int spin = 0; spin < 64; ++spin) {
            if (sys->shutdown_.load(std::memory_order_relaxed)) break;
            if (sys->approx_queued_jobs_.load(std::memory_order_relaxed) > 0) break;
            _mm_pause();
        }
        if (sys->shutdown_.load(std::memory_order_acquire)) break;
        if (sys->approx_queued_jobs_.load(std::memory_order_relaxed) > 0) continue;

#if defined(_WIN32)
        AcquireSRWLockExclusive(&sys->wake_lock_);
        if (!sys->shutdown_.load(std::memory_order_relaxed) &&
            sys->approx_queued_jobs_.load(std::memory_order_relaxed) == 0) {
            SleepConditionVariableSRW(&sys->wake_cv_, &sys->wake_lock_, 2, 0);
        }
        ReleaseSRWLockExclusive(&sys->wake_lock_);
#else
        pthread_mutex_lock(&sys->wake_lock_);
        if (!sys->shutdown_.load(std::memory_order_relaxed) &&
            sys->approx_queued_jobs_.load(std::memory_order_relaxed) == 0) {
            struct timespec ts{};
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 2'000'000L;
            if (ts.tv_nsec >= 1'000'000'000L) { ts.tv_sec += 1; ts.tv_nsec -= 1'000'000'000L; }
            pthread_cond_timedwait(&sys->wake_cv_, &sys->wake_lock_, &ts);
        }
        pthread_mutex_unlock(&sys->wake_lock_);
#endif
    }

#if defined(_WIN32)
    return 0;
#else
    return nullptr;
#endif
}

} // namespace ron
