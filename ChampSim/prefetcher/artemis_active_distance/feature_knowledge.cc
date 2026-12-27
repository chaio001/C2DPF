// Derived from DPC4 Pythia's FeatureKnowledge (Rahul Bera, SAFARI Research Group).
#include "feature_knowledge.h"

#include <algorithm>

namespace artemis_active_distance_detail
{
using artemis_active_distance_params::tiles_per_tiling;
using artemis_active_distance_params::tiling_count;

namespace
{
uint32_t jenkins(uint32_t key)
{
  // Robert Jenkins' 32 bit mix function
  key += (key << 12);
  key ^= (key >> 22);
  key += (key << 4);
  key ^= (key >> 9);
  key += (key << 10);
  key ^= (key >> 2);
  key += (key << 7);
  key ^= (key >> 12);
  return key;
}

uint32_t fold(uint64_t key) { return static_cast<uint32_t>(key) ^ static_cast<uint32_t>(key >> 32); }
} // namespace

feature_knowledge::feature_knowledge() : values(feature_count * tiling_count * tiles_per_tiling) {}

feature_context feature_knowledge::encode(uint64_t pc, int delta)
{
  const auto encoded_delta = static_cast<uint64_t>(delta < 0 ? -delta + 64 : delta);
  const std::array<uint64_t, feature_count> features{pc, (pc << 7) + encoded_delta};
  feature_context context{};
  for (std::size_t feature = 0; feature < feature_count; ++feature) {
    for (std::size_t tiling = 0; tiling < tiling_count; ++tiling) {
      const auto index = feature * tiling_count + tiling;
      context[index] = index * tiles_per_tiling + jenkins(fold(features[feature]) ^ artemis_active_distance_params::tiling_salts[tiling]) % tiles_per_tiling;
    }
  }
  return context;
}

float feature_knowledge::score(const feature_context& context, std::size_t action) const
{
  const auto feature_score = [&](std::size_t first) {
    float sum = 0;
    for (std::size_t tiling = first; tiling < first + tiling_count; ++tiling)
      sum += values[context[tiling]][action];
    return sum / static_cast<float>(tiling_count);
  };
  return std::max(feature_score(0), feature_score(tiling_count));
}

void feature_knowledge::learn(const feature_context& context, std::size_t action, float reward)
{
  for (const auto tile_index : context) {
    auto& value = values[tile_index][action];
    value += artemis_active_distance_params::learning_rate * (reward - value);
  }
}
} // namespace artemis_active_distance_detail
