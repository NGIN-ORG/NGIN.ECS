/// @file LifecycleTests.cpp
/// @brief Non-trivial and move-only component lifetime coverage.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Commands.hpp>
#include <NGIN/ECS/Query.hpp>

#include <memory>
#include <string>
#include <vector>

namespace
{
    struct Tag
    {
    };

    struct MoveOnly
    {
        static inline int Alive = 0;

        explicit MoveOnly(int input)
            : Value(std::make_unique<int>(input))
        {
            ++Alive;
        }

        MoveOnly(MoveOnly&& other) noexcept
            : Value(std::move(other.Value))
        {
            ++Alive;
        }

        MoveOnly& operator=(MoveOnly&& other) noexcept
        {
            Value = std::move(other.Value);
            return *this;
        }

        MoveOnly(const MoveOnly&)            = delete;
        MoveOnly& operator=(const MoveOnly&) = delete;

        ~MoveOnly()
        {
            --Alive;
        }

        std::unique_ptr<int> Value;
    };
}

TEST_CASE("Non-trivial components survive migration and clear", "[ECS][Lifecycle]")
{
    CHECK(MoveOnly::Alive == 0);

    {
        NGIN::ECS::World world;
        const auto entity = world.Spawn(std::string{"alpha"}, std::vector<int>{1, 2, 3}, MoveOnly{7});

        CHECK(world.Get<std::string>(entity) == std::string{"alpha"});
        CHECK(world.Get<std::vector<int>>(entity).size() == std::size_t{3});
        CHECK(*world.Get<MoveOnly>(entity).Value == 7);

        world.Add<Tag>(entity, Tag{});
        CHECK(world.Has<Tag>(entity));
        CHECK(world.Get<std::string>(entity) == std::string{"alpha"});

        CHECK(world.Remove<Tag>(entity));
        CHECK_FALSE(world.Has<Tag>(entity));

        world.Set<std::string>(entity, std::string{"beta"});
        CHECK(world.Get<std::string>(entity) == std::string{"beta"});

        auto& values = world.GetMut<std::vector<int>>(entity);
        values.push_back(4);
        world.MarkChanged<std::vector<int>>(entity);

        NGIN::ECS::Commands commands;
        commands.Spawn(std::string{"gamma"}, std::vector<int>{9}, MoveOnly{11});
        commands.Flush(world);

        NGIN::UIntSize rows = 0;
        NGIN::ECS::Query<NGIN::ECS::Read<std::string>, NGIN::ECS::Read<MoveOnly>> query {world};
        query.ForEach([&](const NGIN::ECS::RowView& row) {
          ++rows;
          CHECK(row.Read<std::string>().size() >= std::size_t {4});
          CHECK(row.Read<MoveOnly>().Value != nullptr);
        });
        CHECK(rows == 2U);

        world.Clear();
        CHECK(world.AliveCount() == 0ULL);
    }

    CHECK(MoveOnly::Alive == 0);
}
