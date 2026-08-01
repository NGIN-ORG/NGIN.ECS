#pragma once

#include <NGIN/Primitives.hpp>

#include <deque>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace NGIN::ECS
{
    enum class DiagnosticsMode
    {
        Disabled,
        Rolling,
        Trace,
    };

    struct DiagnosticsConfig
    {
        DiagnosticsMode Mode {DiagnosticsMode::Disabled};
        NGIN::UIntSize   HistoryLength {120};
        NGIN::UIntSize   TraceEventCapacity {65'536};
    };

    struct SystemProfile
    {
        std::string    Name;
        NGIN::UIntSize SystemIndex {0};
        NGIN::UIntSize StageIndex {0};
        NGIN::UInt64   DurationNanoseconds {0};
        NGIN::UIntSize CommandsRecorded {0};
        bool           Ran {false};
        bool           Failed {false};
        bool           ParallelChunks {false};
        bool           Structural {false};
        bool           MainThread {false};
        bool           Barrier {false};
        NGIN::UIntSize MatchedArchetypes {0};
        NGIN::UIntSize ChunksVisited {0};
        NGIN::UIntSize RowsVisited {0};
    };

    struct StageProfile
    {
        NGIN::UIntSize StageIndex {0};
        NGIN::UInt64   DurationNanoseconds {0};
        std::vector<SystemProfile> Systems;
    };

    struct ScheduleProfile
    {
        std::string    Name;
        std::string    Executor;
        NGIN::UInt64   DurationNanoseconds {0};
        NGIN::UIntSize WorkerCount {0};
        NGIN::UIntSize CommandsApplied {0};
        std::vector<StageProfile> Stages;
    };

    struct FrameProfile
    {
        NGIN::UInt64   FrameIndex {0};
        NGIN::UInt64   SimulationTick {0};
        NGIN::UInt64   ChangeVersion {0};
        NGIN::UInt64   TimestampNanoseconds {0};
        NGIN::UInt64   DurationNanoseconds {0};
        std::vector<ScheduleProfile> Schedules;
    };

    class ProfileHistory
    {
    public:
        explicit ProfileHistory(NGIN::UIntSize capacity = 120)
            : m_capacity(capacity)
        {
            if (capacity == 0)
            {
                throw std::invalid_argument(
                    "ECS diagnostics history capacity must be non-zero.");
            }
        }

        void Push(FrameProfile profile)
        {
            if (m_frames.size() == m_capacity)
            {
                m_frames.pop_front();
            }
            m_frames.push_back(std::move(profile));
        }

        [[nodiscard]] NGIN::UIntSize Size() const noexcept
        {
            return m_frames.size();
        }

        [[nodiscard]] NGIN::UIntSize Capacity() const noexcept
        {
            return m_capacity;
        }

        [[nodiscard]] const FrameProfile& At(NGIN::UIntSize index) const
        {
            if (index >= m_frames.size())
            {
                throw std::out_of_range(
                    "ECS frame profile history index is out of range.");
            }
            return m_frames[index];
        }

        [[nodiscard]] const FrameProfile* Last() const noexcept
        {
            return m_frames.empty() ? nullptr : &m_frames.back();
        }

        [[nodiscard]] const std::deque<FrameProfile>& Frames() const noexcept
        {
            return m_frames;
        }

    private:
        NGIN::UIntSize          m_capacity {120};
        std::deque<FrameProfile> m_frames;
    };

    namespace detail
    {
        [[nodiscard]] inline std::string EscapeTraceJson(std::string_view value)
        {
            constexpr char hex[] = "0123456789abcdef";
            std::string result;
            result.reserve(value.size());
            for (const char rawCharacter : value)
            {
                const auto character = static_cast<unsigned char>(rawCharacter);
                switch (character)
                {
                case '\\': result += "\\\\"; break;
                case '"': result += "\\\""; break;
                case '\b': result += "\\b"; break;
                case '\f': result += "\\f"; break;
                case '\n': result += "\\n"; break;
                case '\r': result += "\\r"; break;
                case '\t': result += "\\t"; break;
                default:
                    if (character < 0x20U)
                    {
                        result += "\\u00";
                        result.push_back(hex[(character >> 4U) & 0x0fU]);
                        result.push_back(hex[character & 0x0fU]);
                    }
                    else
                    {
                        result.push_back(static_cast<char>(character));
                    }
                    break;
                }
            }
            return result;
        }
    }

    [[nodiscard]] inline std::string ChromeTraceJson(
        const ProfileHistory& history,
        NGIN::UIntSize eventCapacity =
            (std::numeric_limits<NGIN::UIntSize>::max)())
    {
        std::ostringstream output;
        output << "{\"schemaVersion\":1,\"traceEvents\":[";
        bool first = true;
        NGIN::UIntSize emitted = 0;
        const auto emit = [&](std::string_view name,
                              std::string_view category,
                              NGIN::UInt64 timestamp,
                              NGIN::UInt64 duration,
                              NGIN::UIntSize thread,
                              auto& stream,
                              bool& isFirst,
                              NGIN::UIntSize& eventCount) {
            if (eventCount >= eventCapacity)
            {
                return;
            }
            ++eventCount;
            if (!isFirst)
            {
                stream << ',';
            }
            isFirst = false;
            stream << "{\"name\":\"" << detail::EscapeTraceJson(name)
                   << "\",\"cat\":\"" << category
                   << "\",\"ph\":\"X\",\"pid\":1,\"tid\":" << thread
                   << ",\"ts\":" << (timestamp / 1000U)
                   << ",\"dur\":" << (duration / 1000U) << '}';
        };

        for (const auto& frame : history.Frames())
        {
            auto cursor = frame.TimestampNanoseconds;
            emit("Frame", "ecs.frame", cursor, frame.DurationNanoseconds, 0,
                 output, first, emitted);
            for (const auto& schedule : frame.Schedules)
            {
                emit(schedule.Name, "ecs.schedule", cursor,
                     schedule.DurationNanoseconds, 0, output, first, emitted);
                auto stageCursor = cursor;
                for (const auto& stage : schedule.Stages)
                {
                    for (const auto& system : stage.Systems)
                    {
                        emit(system.Name, "ecs.system", stageCursor,
                             system.DurationNanoseconds,
                             system.ParallelChunks ? 1U : 0U,
                             output, first, emitted);
                    }
                    stageCursor += stage.DurationNanoseconds;
                }
                cursor += schedule.DurationNanoseconds;
            }
        }
        output << "]}";
        return output.str();
    }
}
