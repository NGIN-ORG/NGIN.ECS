/// @file ArchetypeTests.cpp
/// @brief Signature canonicalization and hashing tests.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/Detail/Archetype.hpp>
#include <NGIN/Memory/SystemAllocator.hpp>

#include <cstdint>
#include <limits>
#include <unordered_map>

namespace
{
    struct C1 { int x; };
    struct C2 { float y; };
    struct Tag {};

    struct alignas(64) Aligned64
    {
        std::byte Data[64] {};
    };

    struct alignas(256) Aligned256
    {
        std::byte Data[256] {};
    };

    struct Large
    {
        std::byte Data[70 * 1024] {};
    };

    struct AllocationState
    {
        struct Record
        {
            NGIN::UIntSize Size {0};
            NGIN::UIntSize Alignment {0};
        };

        NGIN::UIntSize Calls {0};
        NGIN::UIntSize FailAt {(std::numeric_limits<NGIN::UIntSize>::max)()};
        bool MetadataMismatch {false};
        std::unordered_map<void*, Record> Live;

        static void* Allocate(
            void* context,
            NGIN::UIntSize size,
            NGIN::UIntSize alignment) noexcept
        {
            auto& state = *static_cast<AllocationState*>(context);
            const auto call = state.Calls++;
            if (call == state.FailAt)
            {
                return nullptr;
            }

            NGIN::Memory::SystemAllocator allocator;
            void* pointer = allocator.Allocate(size, alignment);
            if (pointer)
            {
                state.Live.emplace(pointer, Record {size, alignment});
            }
            return pointer;
        }

        static void Deallocate(
            void* context,
            void* pointer,
            NGIN::UIntSize size,
            NGIN::UIntSize alignment) noexcept
        {
            auto& state = *static_cast<AllocationState*>(context);
            const auto found = state.Live.find(pointer);
            if (found == state.Live.end() ||
                found->second.Size != size ||
                found->second.Alignment != alignment)
            {
                state.MetadataMismatch = true;
                return;
            }

            state.Live.erase(found);
            NGIN::Memory::SystemAllocator allocator;
            allocator.Deallocate(pointer, size, alignment);
        }

        [[nodiscard]] NGIN::ECS::detail::ChunkMemoryResource Resource() noexcept
        {
            return {
                .Context = this,
                .Allocate = &Allocate,
                .Deallocate = &Deallocate,
            };
        }
    };

    NGIN::Containers::Vector<NGIN::ECS::ComponentInfo> TestComponents()
    {
        NGIN::Containers::Vector<NGIN::ECS::ComponentInfo> components;
        components.EmplaceBack(NGIN::ECS::DescribeComponent<Aligned64>());
        components.EmplaceBack(NGIN::ECS::DescribeComponent<Aligned256>());
        components.EmplaceBack(NGIN::ECS::DescribeComponent<Tag>());
        return components;
    }
}

TEST_CASE("Signature canonicalization", "[ECS][Archetype]")
{
    NGIN::Containers::Vector<NGIN::ECS::TypeId> a;
    a.PushBack(NGIN::ECS::GetTypeId<C2>());
    a.PushBack(NGIN::ECS::GetTypeId<C1>());
    a.PushBack(NGIN::ECS::GetTypeId<Tag>());

    NGIN::Containers::Vector<NGIN::ECS::TypeId> b;
    b.PushBack(NGIN::ECS::GetTypeId<Tag>());
    b.PushBack(NGIN::ECS::GetTypeId<C1>());
    b.PushBack(NGIN::ECS::GetTypeId<C2>());

    const auto s1 = NGIN::ECS::ArchetypeSignature::FromUnordered(std::move(a));
    const auto s2 = NGIN::ECS::ArchetypeSignature::FromUnordered(std::move(b));
    CHECK(s1 == s2);
    CHECK(s1.Hash == s2.Hash);
}

TEST_CASE("Chunk construction releases every partial allocation", "[ECS][Archetype][Failure]")
{
    AllocationState successful;
    const auto components = TestComponents();
    {
        NGIN::ECS::Chunk chunk(components, 4, successful.Resource());
    }
    REQUIRE(successful.Live.empty());
    REQUIRE_FALSE(successful.MetadataMismatch);
    const auto allocationCount = successful.Calls;
    REQUIRE(allocationCount == 3); // One tick block and two non-tag columns.
    for (NGIN::UIntSize failAt = 0; failAt < allocationCount; ++failAt)
    {
        AllocationState state;
        state.FailAt = failAt;

        CHECK_THROWS_AS(
            NGIN::ECS::Chunk(components, 4, state.Resource()),
            std::bad_alloc);
        CHECK(state.Live.empty());
        CHECK_FALSE(state.MetadataMismatch);
    }
}

TEST_CASE("Chunk storage honors alignment and deallocation metadata", "[ECS][Archetype]")
{
    AllocationState state;
    {
        const auto components = TestComponents();
        NGIN::ECS::Chunk chunk(components, 4, state.Resource());

        CHECK(reinterpret_cast<std::uintptr_t>(chunk.ComponentPtr(0, 0)) %
                  alignof(Aligned64) ==
              0);
        CHECK(reinterpret_cast<std::uintptr_t>(chunk.ComponentPtr(1, 0)) %
                  alignof(Aligned256) ==
              0);
        CHECK(chunk.ComponentPtr(2, 0) == nullptr);

        for (NGIN::UIntSize column = 0; column < components.Size(); ++column)
        {
            CHECK(reinterpret_cast<std::uintptr_t>(chunk.AddedTickData(column)) %
                      alignof(NGIN::UInt64) ==
                  0);
            CHECK(reinterpret_cast<std::uintptr_t>(chunk.ChangedTickData(column)) %
                      alignof(NGIN::UInt64) ==
                  0);
        }
    }

    CHECK(state.Live.empty());
    CHECK_FALSE(state.MetadataMismatch);
}

TEST_CASE("Chunk sizing handles oversized rows and invalid capacities", "[ECS][Archetype]")
{
    NGIN::Containers::Vector<NGIN::ECS::TypeId> types;
    types.EmplaceBack(NGIN::ECS::GetTypeId<Large>());
    NGIN::Containers::Vector<NGIN::ECS::ComponentInfo> components;
    components.EmplaceBack(NGIN::ECS::DescribeComponent<Large>());

    NGIN::ECS::Archetype archetype(
        NGIN::ECS::ArchetypeSignature::FromUnordered(std::move(types)),
        components);
    CHECK(archetype.ComputeCapacityForChunkBytes(NGIN::ECS::kDefaultChunkBytes) == 1);
    CHECK_THROWS_AS(NGIN::ECS::Chunk(components, 0), std::invalid_argument);
    CHECK_THROWS_AS(
        NGIN::ECS::Chunk(
            components,
            (std::numeric_limits<NGIN::UIntSize>::max)()),
        std::bad_array_new_length);
}


TEST_CASE("Raw tick columns expose uniform and mixed rows independently", "[ECS][Archetype]")
{
    using namespace NGIN::ECS;
    NGIN::Containers::Vector<ComponentInfo> components;
    components.EmplaceBack(DescribeComponent<Tag>());
    Chunk chunk {components, 4};
    for (NGIN::UIntSize row = 0; row < 3; ++row)
    {
        REQUIRE(chunk.BeginRow(detail::MakeEntityId(row, 1)) == row);
        chunk.InitializeRowTicks(0, row, 7, 1);
    }
    const auto* additions = chunk.AddedTickData(0);
    chunk.SetChangedTick(0, 1, 8, 2);
    const auto* changes = chunk.ChangedTickData(0);
    for (NGIN::UIntSize row = 0; row < 3; ++row)
    {
        CHECK(additions[row] == 7);
        CHECK(changes[row] == (row == 1 ? 8 : 0));
    }
    REQUIRE(chunk.BeginRow(detail::MakeEntityId(3, 1)) == 3);
    chunk.InitializeRowTicks(0, 3, 9, 3);
    CHECK(chunk.AddedTickData(0)[3] == 9);
    CHECK(chunk.ChangedTickData(0)[3] == 0);
    chunk.Reset();
    REQUIRE(chunk.BeginRow(detail::MakeEntityId(0, 2)) == 0);
    chunk.InitializeRowTicks(0, 0, 10, 4);
    CHECK(chunk.ChangedTickData(0)[0] == 0);
    CHECK(chunk.AddedTickData(0)[0] == 10);
}
