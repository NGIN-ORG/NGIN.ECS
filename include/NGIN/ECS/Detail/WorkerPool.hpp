#pragma once

#include <NGIN/Primitives.hpp>

#include <atomic>
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace NGIN::ECS::detail
{
    class WorkerPool final
    {
    public:
        explicit WorkerPool(NGIN::UIntSize requestedWorkers = 0)
        {
            const auto hardware = static_cast<NGIN::UIntSize>(
                std::thread::hardware_concurrency());
            const auto workerCount = requestedWorkers == 0
                                         ? (hardware > 1 ? hardware - 1 : 0)
                                         : requestedWorkers;
            m_workers.reserve(workerCount);
            for (NGIN::UIntSize index = 0; index < workerCount; ++index)
            {
                m_workers.emplace_back([this] { WorkerLoop(); });
            }
        }

        ~WorkerPool()
        {
            {
                std::lock_guard lock(m_stateMutex);
                m_stopping = true;
                ++m_epoch;
            }
            m_workAvailable.notify_all();
            for (auto& worker : m_workers)
            {
                if (worker.joinable())
                {
                    worker.join();
                }
            }
        }

        WorkerPool(const WorkerPool&) = delete;
        WorkerPool& operator=(const WorkerPool&) = delete;

        [[nodiscard]] NGIN::UIntSize WorkerCount() const noexcept
        {
            return m_workers.size();
        }

        template<typename Function>
        void Execute(NGIN::UIntSize taskCount, Function&& function)
        {
            if (taskCount == 0)
            {
                return;
            }
            if (m_workers.empty())
            {
                for (NGIN::UIntSize task = 0; task < taskCount; ++task)
                {
                    std::invoke(function, task);
                }
                return;
            }

            std::lock_guard submissionLock(m_submissionMutex);
            using Callable = std::remove_reference_t<Function>;
            Callable* callable = std::addressof(function);
            {
                std::lock_guard stateLock(m_stateMutex);
                m_context = callable;
                m_invoke = [](void* context, NGIN::UIntSize task) {
                    std::invoke(*static_cast<Callable*>(context), task);
                };
                m_nextTask.store(0, std::memory_order_relaxed);
                m_taskCount = taskCount;
                m_activeWorkers = m_workers.size();
                m_failure = nullptr;
                ++m_epoch;
            }
            m_workAvailable.notify_all();

            std::unique_lock stateLock(m_stateMutex);
            m_workComplete.wait(stateLock, [&] { return m_activeWorkers == 0; });
            m_context = nullptr;
            m_invoke = nullptr;
            auto failure = m_failure;
            stateLock.unlock();
            if (failure)
            {
                std::rethrow_exception(failure);
            }
        }

    private:
        void WorkerLoop()
        {
            NGIN::UInt64 observedEpoch = 0;
            for (;;)
            {
                std::unique_lock stateLock(m_stateMutex);
                m_workAvailable.wait(stateLock, [&] {
                    return m_stopping || m_epoch != observedEpoch;
                });
                if (m_stopping)
                {
                    return;
                }
                observedEpoch = m_epoch;
                auto* context = m_context;
                auto invoke = m_invoke;
                const auto taskCount = m_taskCount;
                stateLock.unlock();

                for (;;)
                {
                    const auto task =
                        m_nextTask.fetch_add(1, std::memory_order_relaxed);
                    if (task >= taskCount)
                    {
                        break;
                    }
                    try
                    {
                        invoke(context, task);
                    }
                    catch (...)
                    {
                        std::lock_guard failureLock(m_stateMutex);
                        if (!m_failure)
                        {
                            m_failure = std::current_exception();
                        }
                    }
                }

                stateLock.lock();
                --m_activeWorkers;
                if (m_activeWorkers == 0)
                {
                    m_workComplete.notify_one();
                }
            }
        }

        using InvokeFn = void (*)(void*, NGIN::UIntSize);

        std::vector<std::thread>   m_workers;
        std::mutex                 m_submissionMutex;
        std::mutex                 m_stateMutex;
        std::condition_variable    m_workAvailable;
        std::condition_variable    m_workComplete;
        std::atomic<NGIN::UIntSize> m_nextTask {0};
        void*                      m_context {nullptr};
        InvokeFn                   m_invoke {nullptr};
        NGIN::UIntSize             m_taskCount {0};
        NGIN::UIntSize             m_activeWorkers {0};
        NGIN::UInt64               m_epoch {0};
        std::exception_ptr         m_failure;
        bool                       m_stopping {false};
    };
}
