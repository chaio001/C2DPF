// Derived from DPC4 Pythia (Rahul Bera, SAFARI Research Group).
#include <algorithm>
#include <tuple>

#include "artemis.h"
#include "cache.h"

namespace
{
struct candidate {
  float score;
  std::size_t action;
  std::size_t distance;
};
} // namespace

void artemis::issue_predictions(std::size_t slot, const page_access& access, uint8_t bandwidth, counters& stats)
{
  using namespace artemis_params;
  const auto bucket = std::min<std::size_t>(bandwidth / 4, degree_by_bandwidth.size() - 1);
  ++stats.bandwidth_buckets[bucket];

  auto& entry = decisions[slot];
  std::array<candidate, action_count> candidates;
  std::array<std::size_t, action_count> legal_actions;
  std::size_t legal_count = 0;
  auto end = candidates.begin();

  // A learner nominates only actions that beat both its no-prefetch
  // score and the configured threshold.
  std::array<float, distance_count> floors;
  for (std::size_t d = 0; d < distance_count; ++d)
    floors[d] = std::max(q_threshold, distance_learners[d].score(entry.context, no_prefetch));

  for (std::size_t action = 0; action < action_count; ++action) {
    if (!access.legal(actions[action]))
      continue;
    legal_actions[legal_count++] = action;

    // Merge duplicate offsets before applying the shared degree budget.
    // On a tie, the nearer learner wins.
    candidate best{q_threshold, action, 0};
    for (std::size_t d = 0; d < distance_count; ++d) {
      const auto score = distance_learners[d].score(entry.context, action);
      if (score > floors[d] && score > best.score)
        best = {score, action, d};
    }
    if (best.score > q_threshold && !has_issued_prediction(access.target_line(action)))
      *end++ = best;
  }

  const auto count = static_cast<std::size_t>(end - candidates.begin());
  const auto selected_end = candidates.begin() + std::min(degree_by_bandwidth[bucket], count);
  std::partial_sort(candidates.begin(), selected_end, end, [](const auto& lhs, const auto& rhs) {
    if (lhs.score != rhs.score)
      return lhs.score > rhs.score;
    return std::tie(lhs.distance, lhs.action) < std::tie(rhs.distance, rhs.action);
  });

  // Rejection by a full PQ is not a no-prefetch decision.
  entry.chose_no_prefetch = selected_end == candidates.begin();
  if (entry.chose_no_prefetch)
    ++stats.no_prefetch;
  for (auto choice = candidates.begin(); choice != selected_end; ++choice) {
    const auto target = access.target_line(choice->action);
    if (!intern_->prefetch_line(champsim::address{target << LOG2_BLOCK_SIZE}, true, 0)) {
      ++stats.pq_rejected;
      break;
    }
    track(slot, target, choice->action, sample_kind::issued);
    ++stats.issued_by_distance[choice->distance];
  }

  // Observe one legal nonzero offset even when the decision is no-prefetch.
  if (legal_count == 0)
    return;
  const auto action = legal_actions[std::uniform_int_distribution<std::size_t>{0, legal_count - 1}(random)];
  const auto samples_end = entry.samples.begin() + entry.size;
  if (std::any_of(entry.samples.begin(), samples_end, [action](const auto& prediction) { return prediction.action == action; }))
    return;
  track(slot, access.target_line(action), action, sample_kind::shadow);
  ++stats.shadow_samples;
}
