#include <NGIN/ECS/Entity.hpp>

#include <algorithm>
#include <stdexcept>

namespace NGIN::ECS
{
    void EntityAllocator::Reserve(NGIN::UIntSize capacity)
    {
        constexpr auto maximumCapacity =
            static_cast<NGIN::UInt64>(detail::kEntityIndexMask) + 1ULL;
        if (capacity > maximumCapacity)
        {
            throw std::length_error("Entity allocator reservation exceeds EntityId capacity.");
        }
        m_generations.Reserve(capacity);
        m_states.Reserve(capacity);
        m_freeList.Reserve(capacity);
    }

    EntityId EntityAllocator::Create()
    {
        if (m_freeList.Size() > 0)
        {
            const auto freeIdx = m_freeList[m_freeList.Size() - 1];
            m_freeList.PopBack();
            m_states[freeIdx] = SlotState::Alive;
            ++m_aliveCount;
            return detail::MakeEntityId(freeIdx, m_generations[freeIdx]);
        }

        const NGIN::UInt64 index = m_generations.Size();
        if (index > detail::kEntityIndexMask)
        {
            return NullEntityId;
        }

        // Reserve all three arrays before publishing an ID. Check each
        // capacity independently so a partially failed Reserve can be retried.
        if (index >= m_generations.Capacity() || index >= m_states.Capacity() ||
            index >= m_freeList.Capacity())
        {
            const auto growth = index + (index >> 1) + 1;
            Reserve(growth > detail::kEntityIndexMask ? detail::kEntityIndexMask + 1 : growth);
        }
        m_generations.PushBack(1);
        m_states.PushBack(SlotState::Alive);
        ++m_aliveCount;
        return detail::MakeEntityId(index, 1);
    }

    NGIN::UIntSize EntityAllocator::RequiredCapacity(NGIN::UIntSize count) const
    {
        constexpr auto limit = (std::min<NGIN::UInt64>)(
            detail::kEntityIndexMask + 1, (std::numeric_limits<NGIN::UIntSize>::max)());
        const auto fresh = count - (std::min)(count, m_freeList.Size());
        if (fresh > limit - m_generations.Size())
        {
            throw std::length_error("Spawn batch exceeds EntityId capacity.");
        }
        return m_generations.Size() + fresh;
    }

    void EntityAllocator::CreateBatch(NGIN::Containers::Vector<EntityId>& output,
                                      NGIN::UIntSize count) noexcept
    {
        m_aliveCount += count;
        while (count && m_freeList.Size())
        {
            const auto index = m_freeList[m_freeList.Size() - 1];
            m_freeList.PopBack();
            m_states[index] = SlotState::Alive;
            output.EmplaceBack(detail::MakeEntityId(index, m_generations[index]));
            --count;
        }
        const auto first = m_generations.Size();
        for (NGIN::UIntSize offset = 0; offset < count; ++offset)
        {
            m_generations.EmplaceBack(1U);
            m_states.EmplaceBack(SlotState::Alive);
            output.EmplaceBack(detail::MakeEntityId(first + offset, 1));
        }
    }

    void EntityAllocator::Destroy(EntityId id)
    {
        if (IsNull(id))
            return;
        const auto index = GetEntityIndex(id);
        if (index >= m_generations.Size())
            return;
        const auto currentGen = m_generations[index];
        if (m_states[index] != SlotState::Alive || currentGen != GetEntityGeneration(id))
            return;

        if (currentGen == (std::numeric_limits<NGIN::UInt32>::max)())
        {
            m_states[index] = SlotState::Retired;
        }
        else
        {
            m_generations[index] = currentGen + 1;
            m_states[index] = SlotState::Free;
            m_freeList.PushBack(index);
        }
        if (m_aliveCount > 0)
            --m_aliveCount;
    }

    bool EntityAllocator::IsAlive(EntityId id) const noexcept
    {
        if (IsNull(id))
            return false;
        const auto index = GetEntityIndex(id);
        if (index >= m_generations.Size())
            return false;
        return m_states[index] == SlotState::Alive &&
               m_generations[index] == GetEntityGeneration(id);
    }

    void EntityAllocator::Clear()
    {
        m_freeList.Reserve(m_generations.Size());
        m_freeList.Clear();
        for (NGIN::UInt64 index = m_generations.Size(); index > 0; --index)
        {
            const auto slotIndex = index - 1;
            if (m_states[slotIndex] == SlotState::Retired)
            {
                continue;
            }
            if (m_generations[slotIndex] == (std::numeric_limits<NGIN::UInt32>::max)())
            {
                m_states[slotIndex] = SlotState::Retired;
                continue;
            }
            ++m_generations[slotIndex];
            m_states[slotIndex] = SlotState::Free;
            m_freeList.PushBack(static_cast<NGIN::UInt32>(slotIndex));
        }
        m_aliveCount = 0;
    }

    NGIN::UInt32 EntityAllocator::GenerationAtIndex(NGIN::UInt64 index) const noexcept
    {
        if (index >= m_generations.Size())
            return 0;
        return m_generations[index];
    }

} // namespace NGIN::ECS
