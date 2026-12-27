// Derived from DPC4 Pythia (Rahul Bera, SAFARI Research Group).
#include <algorithm>
#include <tuple>
#include <vector>

#include "artemis_active_distance.h"
#include "cache.h"

namespace
{
struct candidate {
  float score;
  std::size_t action;
  std::size_t distance;
};
} // namespace

void artemis_active_distance::issue_predictions(std::size_t slot, const page_access& access, uint8_t bandwidth, counters& stats)
{
  using namespace artemis_active_distance_params;
  const auto bucket = std::min<std::size_t>(bandwidth / 4, degree_by_bandwidth.size() - 1);
  ++stats.bandwidth_buckets[bucket];
  const auto degree_limit = degree_by_bandwidth[bucket];
  ++stats.degree_selected[degree_limit];
  ++stats.degree_selected_by_bandwidth[bucket][degree_limit];

  auto& entry = decisions[slot];
  std::array<bool, action_count> selected_actions{};
  std::bitset<max_ranges> winners;
  bool stopped = false;
  // Spend the shared degree budget in distance order. Within a range, the
  // highest-Q eligible actions are preferred. An action is considered only
  // once, even if multiple learners score it above threshold.
  for (std::size_t d = 0; d < ranges.size() && entry.issued_count < degree_limit && !stopped; ++d) {
    std::vector<candidate> candidates;
    for (std::size_t action = 0; action < action_count; ++action) {
      if (action == same_line || !access.legal(actions[action]))
        continue;
      ++stats.legal_offsets;
      const auto score = distance_learners[d].score(entry.context, action);
      if (!(score > q_threshold))
        continue;
      ++stats.above_threshold;
      if (selected_actions[action] || outstanding.count(access.target_line(action)) != 0)
        continue;
      candidates.push_back({score, action, d});
    }
    stats.eligible += candidates.size();
    std::sort(candidates.begin(), candidates.end(), [](const auto& lhs, const auto& rhs) {
      if (lhs.score != rhs.score)
        return lhs.score > rhs.score;
      return lhs.action < rhs.action;
    });
    for (const auto& choice : candidates) {
      if (entry.issued_count >= degree_limit)
        break;
      selected_actions[choice.action] = true;
      ++stats.selected;
      const auto target = access.target_line(choice.action);
      if (!intern_->prefetch_line(champsim::address{target << LOG2_BLOCK_SIZE}, true, 0)) {
        ++stats.pq_rejected;
        stopped = true;
        break;
      }
      entry.issued[entry.issued_count++] = target;
      outstanding.emplace(target, entry.sequence);
      winners.set(choice.distance);
      ++stats.issued_by_distance[choice.distance];
    }
  }
  // Rejection by a full PQ is not a no-prefetch decision.
  if (entry.issued_count == 0 && !stopped)
    ++stats.no_prefetch;
  ++stats.actual_issued_per_decision[entry.issued_count];
  ++stats.actual_issued_by_bandwidth[bucket][entry.issued_count];
  if (winners.count() < entry.issued_count)
    ++stats.multiple_from_one_distance;
}
