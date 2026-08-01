#pragma once

#include <NGIN/ECS/Schedule.hpp>

#include <cmath>
#include <chrono>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace NGIN::ECS
{
    struct ScheduleLabel final
    {
        constexpr ScheduleLabel() noexcept = default;
        explicit constexpr ScheduleLabel(NGIN::UInt64 value) noexcept
            : Value(value)
        {
        }

        [[nodiscard]] explicit constexpr operator bool() const noexcept
        {
            return Value != (std::numeric_limits<NGIN::UInt64>::max)();
        }

        [[nodiscard]] constexpr auto operator<=>(const ScheduleLabel&) const noexcept = default;

        NGIN::UInt64 Value {(std::numeric_limits<NGIN::UInt64>::max)()};
    };

    inline constexpr ScheduleLabel Startup {0};
    inline constexpr ScheduleLabel FixedUpdate {1};
    inline constexpr ScheduleLabel Update {2};
    inline constexpr ScheduleLabel PostUpdate {3};

    enum class ScheduleFrequency
    {
        Once,
        FixedStep,
        Frame,
    };

    struct PipelineEntry
    {
        ScheduleLabel     Label {};
        ScheduleFrequency Frequency {ScheduleFrequency::Frame};
        bool              BeginsChangeBoundary {true};
    };

    struct SimulationConfig
    {
        ExecutionMode Execution {ExecutionMode::Serial};
        NGIN::UIntSize ParallelWorkerCount {0};
        DiagnosticsConfig Diagnostics {};
        double        FixedDeltaTime {1.0 / 60.0};
        NGIN::UIntSize MaxFixedStepsPerFrame {8};
    };

    struct StepResult
    {
        NGIN::UInt64   FrameIndex {0};
        NGIN::UInt64   SimulationTick {0};
        NGIN::UInt64   ChangeVersion {0};
        NGIN::UIntSize FixedSteps {0};
        NGIN::UIntSize SchedulesRun {0};
        NGIN::UIntSize SystemsCompleted {0};
        NGIN::UIntSize CommandsApplied {0};
    };

    class NGIN_ECS_API Simulation
    {
    public:
        explicit Simulation(SimulationConfig config = {})
            : m_config(config),
              m_profiles(config.Diagnostics.HistoryLength)
        {
            if (!std::isfinite(config.FixedDeltaTime) || config.FixedDeltaTime < 0.0)
            {
                throw std::invalid_argument(
                    "Simulation fixed delta time must be finite and non-negative.");
            }
            if (config.MaxFixedStepsPerFrame == 0)
            {
                throw std::invalid_argument(
                    "Simulation must permit at least one fixed step per frame.");
            }
            if (config.Diagnostics.TraceEventCapacity == 0)
            {
                throw std::invalid_argument(
                    "Simulation trace event capacity must be non-zero.");
            }
            switch (config.Execution)
            {
            case ExecutionMode::Serial:
                m_executor = std::make_unique<SerialExecutor>();
                break;
            case ExecutionMode::Parallel:
                m_executor = std::make_unique<ParallelExecutor>(
                    config.ParallelWorkerCount);
                break;
            case ExecutionMode::DeterministicParallel:
                m_executor = std::make_unique<DeterministicParallelExecutor>(
                    config.ParallelWorkerCount);
                break;
            }
            AddSchedule(Startup, "Startup");
            AddSchedule(FixedUpdate, "FixedUpdate");
            AddSchedule(Update, "Update");
            AddSchedule(PostUpdate, "PostUpdate");

            m_pipeline = {
                {Startup, ScheduleFrequency::Once, true},
                {FixedUpdate, ScheduleFrequency::FixedStep, true},
                {Update, ScheduleFrequency::Frame, true},
                {PostUpdate, ScheduleFrequency::Frame, false},
            };
        }

        Simulation(const Simulation&) = delete;
        Simulation& operator=(const Simulation&) = delete;
        Simulation(Simulation&&) = delete;
        Simulation& operator=(Simulation&&) = delete;

        [[nodiscard]] World& GetWorld() noexcept
        {
            return m_world;
        }

        [[nodiscard]] const World& GetWorld() const noexcept
        {
            return m_world;
        }

        template<typename... Components>
        [[nodiscard]] EntityId Spawn(Components&&... components)
        {
            return m_world.Spawn(std::forward<Components>(components)...);
        }

        template<typename... Components>
        [[nodiscard]] NGIN::Containers::Vector<EntityId> SpawnBatch(
            NGIN::UIntSize count,
            const Components&... components)
        {
            return m_world.SpawnBatch(count, components...);
        }

        void Despawn(EntityId entity)
        {
            m_world.Despawn(entity);
        }

        void DespawnBatch(std::span<const EntityId> entities)
        {
            m_world.DespawnBatch(entities);
        }

        void ReserveEntities(NGIN::UIntSize capacity)
        {
            m_world.ReserveEntities(capacity);
        }

        template<typename... Components>
        void ReserveArchetype(NGIN::UIntSize capacity)
        {
            m_world.template ReserveArchetype<Components...>(capacity);
        }

        template<typename Component>
        [[nodiscard]] bool Has(EntityId entity) const noexcept
        {
            return m_world.Has<Component>(entity);
        }

        template<typename Component>
        [[nodiscard]] const std::remove_cvref_t<Component>& Get(EntityId entity) const
        {
            return m_world.Get<Component>(entity);
        }

        template<typename Component>
        [[nodiscard]] std::remove_cvref_t<Component>& GetMutable(EntityId entity)
        {
            return m_world.GetMutable<Component>(entity);
        }

        template<typename T>
        void InsertResource(T&& value)
        {
            m_resources.Insert(std::forward<T>(value));
        }

        template<typename T>
        [[nodiscard]] bool ContainsResource() const noexcept
        {
            return m_resources.Contains<T>();
        }

        template<typename T>
        [[nodiscard]] T& GetResource()
        {
            return m_resources.Get<T>();
        }

        template<typename T>
        [[nodiscard]] const T& GetResource() const
        {
            return m_resources.Get<const T>();
        }

        template<typename T>
        void SendEvent(T&& event)
        {
            using Event = std::remove_cvref_t<T>;
            m_events.Channel<Event>().Pending.emplace_back(
                std::forward<T>(event));
        }

        [[nodiscard]] NGIN::ECS::Schedule& Schedule(ScheduleLabel label)
        {
            return EntryFor(label).Get();
        }

        [[nodiscard]] const NGIN::ECS::Schedule& Schedule(ScheduleLabel label) const
        {
            return EntryFor(label).Get();
        }

        [[nodiscard]] ScheduleLabel CreateSchedule(std::string_view name)
        {
            if (name.empty())
            {
                throw std::invalid_argument("ECS schedule names cannot be empty.");
            }
            for (const auto& entry : m_schedules)
            {
                if (entry.Name == name)
                {
                    throw std::invalid_argument(
                        "Duplicate ECS schedule name: " + std::string(name));
                }
            }
            const ScheduleLabel label {m_nextCustomLabel++};
            AddSchedule(label, name);
            return label;
        }

        [[nodiscard]] std::string_view ScheduleName(ScheduleLabel label) const
        {
            return EntryFor(label).Name;
        }

        [[nodiscard]] const std::vector<PipelineEntry>& Pipeline() const noexcept
        {
            return m_pipeline;
        }

        void SetPipeline(std::vector<PipelineEntry> pipeline)
        {
            ValidatePipeline(pipeline);
            m_pipeline = std::move(pipeline);
            m_startupCompleted = false;
        }

        void ResetStartup() noexcept
        {
            m_startupCompleted = false;
        }

        [[nodiscard]] NGIN::UInt64 FrameIndex() const noexcept
        {
            return m_frameIndex;
        }

        [[nodiscard]] NGIN::UInt64 SimulationTick() const noexcept
        {
            return m_simulationTick;
        }

        [[nodiscard]] double FixedAccumulator() const noexcept
        {
            return m_fixedAccumulator;
        }

        [[nodiscard]] const StepResult& LastStepResult() const noexcept
        {
            return m_lastStepResult;
        }

        [[nodiscard]] const ProfileHistory& Profiles() const noexcept
        {
            return m_profiles;
        }

        [[nodiscard]] const FrameProfile* LastFrameProfile() const noexcept
        {
            return m_profiles.Last();
        }

        [[nodiscard]] std::string ExportChromeTrace() const
        {
            return ChromeTraceJson(
                m_profiles,
                m_config.Diagnostics.TraceEventCapacity);
        }

        [[nodiscard]] StepResult Step(FrameInfo frame)
        {
            if (!std::isfinite(frame.DeltaTime) || frame.DeltaTime < 0.0)
            {
                throw std::invalid_argument(
                    "Simulation frame delta time must be finite and non-negative.");
            }

            const bool profiling =
                m_config.Diagnostics.Mode != DiagnosticsMode::Disabled;
            const auto profileStarted = profiling
                ? std::chrono::steady_clock::now()
                : std::chrono::steady_clock::time_point {};

            ++m_frameIndex;
            frame.FrameIndex = m_frameIndex;
            if (profiling)
            {
                m_activeProfile.emplace();
                m_activeProfile->FrameIndex = m_frameIndex;
                m_activeProfile->TimestampNanoseconds =
                    static_cast<NGIN::UInt64>(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(
                            profileStarted.time_since_epoch()).count());
            }
            StepResult result {};
            result.FrameIndex = m_frameIndex;
            result.SimulationTick = m_simulationTick;
            result.ChangeVersion = m_world.CurrentChangeVersion();
            m_lastStepResult = result;

            if (!m_startupCompleted)
            {
                for (const auto& entry : m_pipeline)
                {
                    if (entry.Frequency == ScheduleFrequency::Once)
                    {
                        RunPipelineEntry(entry, frame, {}, result);
                    }
                }
                m_startupCompleted = true;
            }

            if (m_config.FixedDeltaTime > 0.0)
            {
                m_fixedAccumulator += frame.DeltaTime;
                while (m_fixedAccumulator >= m_config.FixedDeltaTime &&
                       result.FixedSteps < m_config.MaxFixedStepsPerFrame)
                {
                    ++m_simulationTick;
                    FixedStepInfo fixed {
                        .DeltaTime = m_config.FixedDeltaTime,
                        .SubstepIndex = result.FixedSteps,
                    };
                    for (const auto& entry : m_pipeline)
                    {
                        if (entry.Frequency != ScheduleFrequency::FixedStep)
                        {
                            continue;
                        }
                        RunPipelineEntry(
                            entry,
                            frame,
                            fixed,
                            result);
                    }
                    m_fixedAccumulator -= m_config.FixedDeltaTime;
                    ++result.FixedSteps;
                }
            }

            ++m_simulationTick;
            for (const auto& entry : m_pipeline)
            {
                if (entry.Frequency != ScheduleFrequency::Frame)
                {
                    continue;
                }
                RunPipelineEntry(
                    entry,
                    frame,
                    {},
                    result);
            }

            result.SimulationTick = m_simulationTick;
            result.ChangeVersion = m_world.CurrentChangeVersion();
            m_lastStepResult = result;
            if (profiling)
            {
                FinishActiveProfile(result);
            }
            return result;
        }

    private:
        struct ScheduleEntry
        {
            ScheduleLabel                       Label {};
            std::string                         Name;
            std::unique_ptr<NGIN::ECS::Schedule> ScheduleValue;

            [[nodiscard]] NGIN::ECS::Schedule& Get() const noexcept
            {
                return *ScheduleValue;
            }

        };

        void AddSchedule(ScheduleLabel label, std::string_view name)
        {
            ScheduleEntry entry {};
            entry.Label = label;
            entry.Name = std::string(name);
            entry.ScheduleValue = std::make_unique<NGIN::ECS::Schedule>();
            entry.ScheduleValue->SetDiagnosticName(name);
            m_schedules.push_back(std::move(entry));
        }

        [[nodiscard]] ScheduleEntry& EntryFor(ScheduleLabel label)
        {
            for (auto& entry : m_schedules)
            {
                if (entry.Label == label)
                {
                    return entry;
                }
            }
            throw std::out_of_range("ECS ScheduleLabel is not registered.");
        }

        [[nodiscard]] const ScheduleEntry& EntryFor(ScheduleLabel label) const
        {
            for (const auto& entry : m_schedules)
            {
                if (entry.Label == label)
                {
                    return entry;
                }
            }
            throw std::out_of_range("ECS ScheduleLabel is not registered.");
        }

        void ValidatePipeline(const std::vector<PipelineEntry>& pipeline) const
        {
            auto priorFrequency = ScheduleFrequency::Once;
            for (const auto& entry : pipeline)
            {
                static_cast<void>(EntryFor(entry.Label));
                if (static_cast<int>(entry.Frequency) <
                    static_cast<int>(priorFrequency))
                {
                    throw std::invalid_argument(
                        "Simulation pipeline frequencies must be ordered Once, FixedStep, Frame.");
                }
                priorFrequency = entry.Frequency;
            }
        }

        void RunPipelineEntry(
            const PipelineEntry& entry,
            const FrameInfo& frame,
            const FixedStepInfo& fixed,
            StepResult& result)
        {
            if (entry.BeginsChangeBoundary)
            {
                m_events.AdvanceBoundary();
                m_world.AdvanceChangeVersion();
            }

            RunContext context {
                .Frame = frame,
                .FixedStep = fixed,
                .SimulationTick = m_simulationTick,
                .ChangeVersion = m_world.CurrentChangeVersion(),
                .IsFixedStep = entry.Frequency == ScheduleFrequency::FixedStep,
                .Resources = &m_resources,
                .Events = &m_events,
                .Diagnostics = m_config.Diagnostics.Mode,
            };
            result.SimulationTick = m_simulationTick;
            result.ChangeVersion = m_world.CurrentChangeVersion();
            m_lastStepResult = result;
            RunResult run {};
            try
            {
                run = EntryFor(entry.Label).Get().Run(
                    m_world,
                    *m_executor,
                    context);
            }
            catch (...)
            {
                if (m_activeProfile)
                {
                    m_activeProfile->Schedules.push_back(
                        EntryFor(entry.Label).Get().CaptureProfile(
                            m_executor->WorkerCount()));
                    result.SimulationTick = m_simulationTick;
                    result.ChangeVersion = m_world.CurrentChangeVersion();
                    m_lastStepResult = result;
                    FinishActiveProfile(result);
                }
                throw;
            }
            if (m_activeProfile)
            {
                m_activeProfile->Schedules.push_back(
                    EntryFor(entry.Label).Get().CaptureProfile(
                        m_executor->WorkerCount()));
            }
            ++result.SchedulesRun;
            result.SystemsCompleted += run.SystemsCompleted;
            result.CommandsApplied += run.CommandsApplied;
            result.SimulationTick = m_simulationTick;
            result.ChangeVersion = m_world.CurrentChangeVersion();
            m_lastStepResult = result;
        }

        void FinishActiveProfile(const StepResult& result)
        {
            if (!m_activeProfile)
            {
                return;
            }
            const auto now = static_cast<NGIN::UInt64>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now().time_since_epoch())
                    .count());
            m_activeProfile->SimulationTick = result.SimulationTick;
            m_activeProfile->ChangeVersion = result.ChangeVersion;
            m_activeProfile->DurationNanoseconds =
                now - m_activeProfile->TimestampNanoseconds;
            m_profiles.Push(std::move(*m_activeProfile));
            m_activeProfile.reset();
        }

        SimulationConfig                m_config {};
        ProfileHistory                  m_profiles;
        std::optional<FrameProfile>     m_activeProfile;
        World                           m_world;
        detail::ResourceStore           m_resources;
        detail::EventStore              m_events;
        std::unique_ptr<Executor>       m_executor;
        std::vector<ScheduleEntry>      m_schedules;
        std::vector<PipelineEntry>      m_pipeline;
        NGIN::UInt64                    m_nextCustomLabel {4};
        NGIN::UInt64                    m_frameIndex {0};
        NGIN::UInt64                    m_simulationTick {0};
        double                          m_fixedAccumulator {0.0};
        bool                            m_startupCompleted {false};
        StepResult                      m_lastStepResult {};
    };
}
