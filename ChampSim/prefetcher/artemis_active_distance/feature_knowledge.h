#ifndef ARTEMIS_ACTIVE_ENV_FEATURE_KNOWLEDGE_H
#define ARTEMIS_ACTIVE_ENV_FEATURE_KNOWLEDGE_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "artemis_active_distance_params.h"

namespace artemis_active_distance_detail
{
inline constexpr std::size_t feature_count = 2;

using feature_context = std::array<std::size_t, feature_count * artemis_active_distance_params::tiling_count>;

// One learner owns the PC and PC + page-local delta tables for a single distance.
class feature_knowledge
{
public:
  feature_knowledge();
  static feature_context encode(uint64_t pc, int delta);
  float score(const feature_context& context, std::size_t action) const;
  void learn(const feature_context& context, std::size_t action, float reward);

private:
  using tile = std::array<float, artemis_active_distance_params::action_count>;
  std::vector<tile> values;
};
} // namespace artemis_active_distance_detail

#endif
