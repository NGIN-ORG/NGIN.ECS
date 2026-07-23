# Captured on 2026-07-23 before the first-release hot-path refactor.
# Environment: Windows 11, Clang 22.1.8, Debug, 100,000 entities.
set(NGIN_ECS_BASELINE_SPAWN_US 74447)
set(NGIN_ECS_BASELINE_COMMANDS_US 95853)
set(NGIN_ECS_BASELINE_DESPAWN_US 68779)

# Storage geometry did not change during the refactor. These byte counts are
# the exact baseline allocation totals for the benchmark archetypes.
set(NGIN_ECS_BASELINE_THREE_COMPONENT_BYTES 8058960)
set(NGIN_ECS_BASELINE_TWO_COMPONENT_BYTES 6422528)
