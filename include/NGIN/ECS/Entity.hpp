#pragma once

#include <NGIN/ECS/Export.hpp>
#include <NGIN/Primitives.hpp>
#include <NGIN/Containers/Vector.hpp>

#include <compare>
#include <cstddef>
#include <functional>
#include <limits>

namespace NGIN::ECS
{
    struct EntityId;

    namespace detail
    {
        struct EntityAllocatorTestAccess;
        [[nodiscard]] constexpr EntityId MakeEntityId(NGIN::UInt64 index, NGIN::UInt32 generation) noexcept;

        inline constexpr NGIN::UInt64 kEntityIndexBits       = 32ULL;
        inline constexpr NGIN::UInt64 kEntityGenerationBits  = 32ULL;
        inline constexpr NGIN::UInt64 kEntityIndexMask       = (NGIN::UInt64(1) << kEntityIndexBits) - 1ULL;
        inline constexpr NGIN::UInt64 kEntityGenerationMask  = (NGIN::UInt64(1) << kEntityGenerationBits) - 1ULL;
        inline constexpr NGIN::UInt64 kEntityGenerationShift = kEntityIndexBits;
    }// namespace detail

    struct EntityId final
    {
        constexpr EntityId() noexcept = default;

        [[nodiscard]] explicit constexpr operator bool() const noexcept
        {
            return m_value != 0;
        }

        [[nodiscard]] constexpr auto operator<=>(const EntityId&) const noexcept = default;

        [[nodiscard]] constexpr NGIN::UInt64 PackedValue() const noexcept
        {
            return m_value;
        }

    private:
        explicit constexpr EntityId(NGIN::UInt64 value) noexcept
            : m_value(value)
        {
        }

        NGIN::UInt64 m_value {0};

        friend constexpr EntityId detail::MakeEntityId(NGIN::UInt64, NGIN::UInt32) noexcept;
    };

    inline constexpr EntityId NullEntityId {};

    [[nodiscard]] inline constexpr NGIN::UInt32 GetEntityIndex(EntityId id) noexcept
    {
        return static_cast<NGIN::UInt32>(id.PackedValue() & detail::kEntityIndexMask);
    }

    [[nodiscard]] inline constexpr NGIN::UInt32 GetEntityGeneration(EntityId id) noexcept
    {
        return static_cast<NGIN::UInt32>(
                (id.PackedValue() >> detail::kEntityGenerationShift) & detail::kEntityGenerationMask);
    }

    namespace detail
    {
        [[nodiscard]] inline constexpr EntityId MakeEntityId(
                NGIN::UInt64 index,
                NGIN::UInt32 generation) noexcept
        {
            return EntityId {
                    (static_cast<NGIN::UInt64>(generation) << kEntityGenerationShift) |
                    (index & kEntityIndexMask)};
        }
    }// namespace detail

    [[nodiscard]] inline constexpr bool IsNull(EntityId id) noexcept
    {
        return !static_cast<bool>(id);
    }

    /// @brief Free-list entity allocator with generation counters.
    class NGIN_ECS_API EntityAllocator
    {
    public:
        EntityAllocator() = default;

        [[nodiscard]] EntityId     Create();
        void                       Destroy(EntityId id);
        [[nodiscard]] bool         IsAlive(EntityId id) const noexcept;
        [[nodiscard]] NGIN::UInt64 AliveCount() const noexcept { return m_aliveCount; }

        void Reserve(NGIN::UIntSize capacity);

        void Clear();

        [[nodiscard]] NGIN::UInt32 GenerationAtIndex(NGIN::UInt64 index) const noexcept;

    private:
        friend class World;

        [[nodiscard]] NGIN::UIntSize RequiredCapacity(NGIN::UIntSize count) const;

        // The caller reserves space for the whole batch before publishing rows.
        void CreateBatch(NGIN::Containers::Vector<EntityId>& output, NGIN::UIntSize count) noexcept;

        enum class SlotState : NGIN::UInt8
        {
            Free,
            Alive,
            Retired,
        };

        NGIN::Containers::Vector<NGIN::UInt32> m_generations;
        NGIN::Containers::Vector<SlotState>    m_states;
        NGIN::Containers::Vector<NGIN::UInt32> m_freeList;
        NGIN::UInt64                           m_aliveCount {0};

        friend struct detail::EntityAllocatorTestAccess;
    };

}// namespace NGIN::ECS

template<>
struct std::hash<NGIN::ECS::EntityId>
{
    [[nodiscard]] std::size_t operator()(NGIN::ECS::EntityId entity) const noexcept
    {
        return std::hash<NGIN::UInt64> {}(entity.PackedValue());
    }
};
