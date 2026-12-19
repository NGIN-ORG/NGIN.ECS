#pragma once

#include <NGIN/ECS/Entity.hpp>
#include <NGIN/ECS/World.hpp>

namespace NGIN::ECS::detail
{
    struct EntityAllocatorTestAccess
    {
        static void ForceGeneration(
            EntityAllocator& allocator,
            NGIN::UInt32 index,
            NGIN::UInt32 generation)
        {
            allocator.m_generations[index] = generation;
        }
    };

    struct WorldTestAccess
    {
        static void SetSequence(World& world, NGIN::UInt64 sequence) noexcept
        {
            world.m_writeSequence = sequence;
        }

        static void SetTicks(
            World& world,
            NGIN::UInt64 current,
            NGIN::UInt64 previous) noexcept
        {
            world.m_currentChangeVersion = current;
            world.m_previousChangeVersion = previous;
        }
    };
}
