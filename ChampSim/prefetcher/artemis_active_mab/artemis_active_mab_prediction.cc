// Derived from DPC4 Pythia (Rahul Bera, SAFARI Research Group).
#include <algorithm>
#include <tuple>

#include "artemis_active_mab.h"
#include "cache.h"

namespace
{
struct candidate {
  float score;
  std::size_t action;
  std::size_t distance;
};
} // namespace

void artemis_active_mab::issue_predictions(std::size_t slot, const page_access& access, uint8_t bandwidth, counters& stats)
{
  using namespace artemis_active_mab_params;
  const auto bucket = std::min<std::size_t>(bandwidth / 4, degree_by_bandwidth.size() - 1);
  ++stats.bandwidth_buckets[bucket];
  const auto degree_limit = degree_by_bandwidth[bucket];
  ++stats.degree_selected[degree_limit];
  ++stats.degree_selected_by_bandwidth[bucket][degree_limit];

  const auto mask = control.mask(intern_->warmup);
  auto& entry = decisions[slot];
  std::array<candidate, action_count> candidates;
  auto end = candidates.begin();
  // Same-line reuse is learned normally. It cannot generate a useful request
  // for the line that just triggered this lookup, nor veto other predictions.
  for (std::size_t action = 0; action < action_count; ++action) {
    if (action == same_line || !access.legal(actions[action]))
      continue;

    // Merge duplicate offsets before applying the shared degree budget.
    // On a tie, the nearer learner wins.
    candidate best{q_threshold, action, 0};
    for (std::size_t d = 0; d < distance_count; ++d) {
      if ((mask & (1U << d)) == 0)
        continue;
      const auto score = distance_learners[d].score(entry.context, action);
      if (score > best.score)
        best = {score, action, d};
    }
    if (best.score > q_threshold && outstanding.count(access.target_line(action)) == 0)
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
  std::bitset<distance_count> winners;
  if (selected_end == candidates.begin())
    ++stats.no_prefetch;
  for (auto choice = candidates.begin(); choice != selected_end; ++choice) {
    const auto target = access.target_line(choice->action);
    if (!intern_->prefetch_line(champsim::address{target << LOG2_BLOCK_SIZE}, true, 0)) {
      ++stats.pq_rejected;
      break;
    }
    entry.issued[entry.issued_count++] = target;
    outstanding.emplace(target, entry.sequence);
    winners.set(choice->distance);
    ++stats.issued_by_distance[choice->distance];
  }
  if (!intern_->warmup)
    control.record(count, degree_limit, entry.issued_count);
  ++stats.actual_issued_per_decision[entry.issued_count];
  ++stats.actual_issued_by_bandwidth[bucket][entry.issued_count];
  if (winners.count() < entry.issued_count)
    ++stats.multiple_from_one_distance;
}
