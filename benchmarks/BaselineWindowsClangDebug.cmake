# Refreshed on 2026-08-01 after the 0.3 query-plan, batch-spawn, transition,
# change-boundary, and executor redesign.
# Environment: Windows 11, Clang 22.1.8, Debug, 100,000 entities.
set(NGIN_ECS_BASELINE_SPAWN_US 85254)
set(NGIN_ECS_BASELINE_COMMANDS_US 109528)
set(NGIN_ECS_BASELINE_DESPAWN_US 81660)

# Storage geometry did not change during the refactor. These byte counts are
# the exact baseline allocation totals for the benchmark archetypes.
set(NGIN_ECS_BASELINE_THREE_COMPONENT_BYTES 8058960)
set(NGIN_ECS_BASELINE_TWO_COMPONENT_BYTES 6422528)
