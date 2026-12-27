// Derived from DPC4 Pythia (Rahul Bera, SAFARI Research Group).
#include "artemis_active_mab.h"

#include <algorithm>
#include <cassert>

void artemis_active_mab::observe_load(const page_access& access, counters& stats)
{
  using namespace artemis_active_mab_params;
  const auto [begin, end] = by_page.equal_range(access.base_line);
  for (auto it = begin; it != end; ++it) {
    auto& entry = decisions[it->second];
    const int delta = access.offset - entry.offset;
    if (delta < min_delta || delta > max_delta)
      continue;
    const auto action = action_index[delta - min_delta];
    if (action == action_count)
      continue;

    // Count all intervening LOADs, even ones on other pages.
    const auto age = sequence - entry.sequence - 1;
    const auto upper = std::lower_bound(distance_limits.begin(), distance_limits.end(), age);
    assert(upper != distance_limits.end());
    const auto d = static_cast<std::size_t>(upper - distance_limits.begin());
    auto& labels = entry.matches[action];
    if (!labels.test(d)) {
      labels.set(d);
      ++stats.matches_by_distance[d];
    }
  }
}

void artemis_active_mab::evict_and_train(std::size_t slot, int page_lines, counters& stats)
{
  using namespace artemis_active_mab_params;
  auto& entry = decisions[slot];
  const page_access origin{entry.base_line, entry.offset, page_lines};
  ++stats.trained_decisions;
  for (std::size_t a = 0; a < action_count; ++a) {
    if (!origin.legal(actions[a]))
      continue;
    const auto labels = entry.matches[a];
    ++stats.trained_samples;
    if (labels.none())
      ++stats.expired_samples;
    if (labels.count() > 1)
      ++stats.multi_distance_samples;
    if (a == same_line)
      stats.same_line_positive += labels.count();
    for (std::size_t d = 0; d < distance_count; ++d) {
      distance_learners[d].learn(entry.context, a, labels[d] ? reward_match : reward_mismatch);
      stats.positive_updates[d] += labels[d];
    }
  }

  const auto [begin, end] = by_page.equal_range(entry.base_line);
  const auto old = std::find_if(begin, end, [slot](const auto& item) { return item.second == slot; });
  assert(old != end);
  by_page.erase(old);
  // A later decision may have issued the same address again since its first use.
  for (std::size_t i = 0; i < entry.issued_count; ++i) {
    const auto it = outstanding.find(entry.issued[i]);
    if (it != outstanding.end() && it->second == entry.sequence)
      outstanding.erase(it);
  }
  entry = decision{};
}
