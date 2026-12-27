// Derived from DPC4 Pythia (Rahul Bera, SAFARI Research Group).
#include <algorithm>
#include <cassert>

#include "artemis.h"

void artemis::observe_load(uint64_t line, counters& stats)
{
  const auto [begin, end] = pending.equal_range(line);
  for (auto match = begin; match != end; ++match) {
    const auto [slot, index] = match->second;
    auto& entry = decisions[slot];
    auto& prediction = entry.samples[index];
    // The next observed LOAD has zero intervening decisions.
    const auto age = sequence - entry.sequence - 1;
    const auto& limits = artemis_params::distance_limits;
    const auto upper = std::lower_bound(limits.begin(), limits.end(), age);
    assert(upper != limits.end());
    const auto distance = static_cast<std::size_t>(upper - limits.begin());
    if (prediction.matches[distance])
      continue;
    if (prediction.kind == sample_kind::shadow && prediction.matches.none())
      ++stats.matched_shadow;
    prediction.matches.set(distance);
    ++stats.matches_by_distance[distance];
  }
}

void artemis::evict_and_train(std::size_t slot, uint8_t bandwidth, counters& stats)
{
  using namespace artemis_params;
  auto& entry = decisions[slot];
  if (entry.chose_no_prefetch) {
    const auto reward = bandwidth >= high_bw_threshold ? reward_hbw_none : reward_none;
    for (auto& learner : distance_learners)
      learner.learn(entry.context, no_prefetch, reward);
    ++stats.trained_no_prefetch;
  }

  for (std::size_t i = 0; i < entry.size; ++i) {
    const auto& prediction = entry.samples[i];
    for (std::size_t d = 0; d < distance_count; ++d) {
      const bool matched = prediction.matches[d];
      distance_learners[d].learn(entry.context, prediction.action, matched ? reward_match : reward_mismatch);
      if (matched)
        ++stats.positive_updates[d];
    }
    ++stats.trained_samples;
    if (prediction.matches.none())
      ++stats.expired_samples;
    if (prediction.matches.count() > 1)
      ++stats.multi_distance_samples;

    const auto [begin, end] = pending.equal_range(prediction.line);
    const auto match = std::find_if(begin, end, [slot, i](const auto& item) { return item.second.slot == slot && item.second.index == i; });
    assert(match != end);
    pending.erase(match);
  }
  entry.size = 0;
  entry.chose_no_prefetch = false;
}

void artemis::track(std::size_t slot, uint64_t line, std::size_t action, sample_kind kind)
{
  auto& entry = decisions[slot];
  assert(action != artemis_params::no_prefetch);
  assert(entry.size < entry.samples.size());
  pending.emplace(line, sample_ref{slot, entry.size});
  entry.samples[entry.size++] = {line, action, kind, {}};
}

bool artemis::has_issued_prediction(uint64_t line) const
{
  // Keep matched samples observable without suppressing a new issue.
  const auto [begin, end] = pending.equal_range(line);
  return std::any_of(begin, end, [this](const auto& item) {
    const auto [slot, index] = item.second;
    const auto& prediction = decisions[slot].samples[index];
    return prediction.kind == sample_kind::issued && prediction.matches.none();
  });
}
