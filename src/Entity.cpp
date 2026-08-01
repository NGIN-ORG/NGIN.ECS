#include <NGIN/ECS/Entity.hpp>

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

        const auto requiredSize = index + 1;
        auto       targetCapacity = m_generations.Capacity();
        if (targetCapacity < requiredSize)
        {
            targetCapacity = targetCapacity == 0
                ? 1
                : targetCapacity + (targetCapacity >> 1) + 1;
        }
        if (targetCapacity < m_states.Capacity())
            targetCapacity = m_states.Capacity();
        if (targetCapacity < m_freeList.Capacity())
            targetCapacity = m_freeList.Capacity();
        if (targetCapacity < requiredSize)
            targetCapacity = requiredSize;

        m_generations.Reserve(targetCapacity);
        m_states.Reserve(targetCapacity);
        m_freeList.Reserve(targetCapacity);
        m_generations.PushBack(1);
        m_states.PushBack(SlotState::Alive);
        ++m_aliveCount;
        return detail::MakeEntityId(index, 1);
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
