#ifndef ARTEMIS_ACTIVE_MAB_PARAMS_H
#define ARTEMIS_ACTIVE_MAB_PARAMS_H

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace artemis_active_mab_params
{
// Prediction distances count intervening LLC data LOAD decisions.
inline constexpr std::array<unsigned, 4> distance_limits{7, 31, 127, 255};

// Cache-line deltas. Zero predicts another LOAD to the same line.
// The position in this list is the Q-table column, including for sparse lists.
inline constexpr std::array actions{
    -63, -62, -61, -60, -59, -58, -57, -56, -55, -54, -53, -52, -51, -50, -49, -48,
    -47, -46, -45, -44, -43, -42, -41, -40, -39, -38, -37, -36, -35, -34, -33, -32,
    -31, -30, -29, -28, -27, -26, -25, -24, -23, -22, -21, -20, -19, -18, -17, -16,
    -15, -14, -13, -12, -11, -10, -9, -8, -7, -6, -5, -4, -3, -2, -1, 0,
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
    17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32,
    33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48,
    49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63};

// Mode learning and page-local history.
inline constexpr std::size_t page_history_size = 64;
inline constexpr std::size_t tiles_per_tiling = 128;
inline constexpr std::array<uint32_t, 3> tiling_salts{0xaca081b9, 0x666a1c67, 0xc11d6a53};
inline constexpr float learning_rate = 0.006508803f;
inline constexpr float reward_match = 20.0f;
inline constexpr float reward_mismatch = -8.0f;
// A candidate's score must strictly exceed the threshold to be issued.
// get_dram_bw() reports 16 levels. Each entry covers four consecutive levels.
inline constexpr float q_threshold = 6.0f;
inline constexpr std::array<std::size_t, 4> degree_by_bandwidth{6, 4, 2, 1};

// Derived sizes keep the tables consistent when tuning the parameters above.
inline constexpr std::size_t action_count = actions.size();
inline constexpr std::size_t same_line = [] {
  for (std::size_t i = 0; i < action_count; ++i)
    if (actions[i] == 0)
      return i;
  return action_count;
}();
inline constexpr std::size_t distance_count = distance_limits.size();
inline constexpr std::size_t tracking_capacity = std::size_t{distance_limits.back()} + 1;
inline constexpr std::size_t tiling_count = tiling_salts.size();
inline constexpr std::size_t max_degree = *std::max_element(degree_by_bandwidth.begin(), degree_by_bandwidth.end());

// Direct lookup also supports a sparse or reordered action list.
inline constexpr int min_delta = *std::min_element(actions.begin(), actions.end());
inline constexpr int max_delta = *std::max_element(actions.begin(), actions.end());
inline constexpr auto action_index = [] {
  std::array<std::size_t, max_delta - min_delta + 1> index{};
  for (auto& i : index)
    i = action_count;
  for (std::size_t i = 0; i < action_count; ++i)
    index[actions[i] - min_delta] = i;
  return index;
}();

constexpr bool ordered_distance_limits()
{
  for (std::size_t i = 1; i < distance_count; ++i) {
    if (distance_limits[i - 1] >= distance_limits[i])
      return false;
  }
  return true;
}

static_assert(ordered_distance_limits(), "Each distance upper bound must exceed the previous bound");
static_assert(same_line < action_count, "Include the same-line action (0)");
static_assert([] {
  for (std::size_t i = 0; i < action_count; ++i)
    for (std::size_t j = 0; j < i; ++j)
      if (actions[i] == actions[j])
        return false;
  return true;
}(), "Action offsets must be unique");
static_assert(page_history_size > 0 && tiles_per_tiling > 0);
static_assert(learning_rate > 0 && learning_rate <= 1);
static_assert(reward_match > 0 && reward_mismatch < 0);
} // namespace artemis_active_mab_params

#endif
