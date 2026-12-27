// Derived from DPC4 Pythia (Rahul Bera, SAFARI Research Group).
#include "artemis_active_mab.h"

#include <algorithm>
#include <iostream>
#include <nlohmann/json.hpp>

#include "cache.h"
#include "dpc_api.h"

void artemis_active_mab::prefetcher_initialize()
{
  control.initialize();
  decisions.resize(artemis_active_mab_params::tracking_capacity);
  by_page.reserve(artemis_active_mab_params::tracking_capacity);
  outstanding.reserve(artemis_active_mab_params::tracking_capacity * (artemis_active_mab_params::max_degree + 1));
}

void artemis_active_mab::prefetcher_cycle_operate()
{
  // Single core, LLC and core run at the same frequency.
  if (!intern_->warmup)
    control.tick();
}

uint32_t artemis_active_mab::prefetcher_cache_operate(champsim::address address, champsim::address ip, uint8_t, bool, access_type type, uint32_t metadata)
{
  if (type != access_type::LOAD)
    return metadata;

  const auto byte_address = address.to<uint64_t>();
  const auto line = byte_address >> LOG2_BLOCK_SIZE;
  const auto page = byte_address >> LOG2_PAGE_SIZE;
  const auto page_lines = static_cast<int>(PAGE_SIZE / BLOCK_SIZE);
  const auto offset = static_cast<int>(line % static_cast<uint64_t>(page_lines));
  const page_access access{line - static_cast<uint64_t>(offset), offset, page_lines};
  auto& stats = intern_->warmup ? warmup_stats : roi_stats;
  const auto bandwidth = get_dram_bw();

  // The oldest entry can still match at distance 255 on its eviction LOAD.
  observe_load(access, stats);
  outstanding.erase(line);
  const auto slot = static_cast<std::size_t>(sequence % decisions.size());
  if (sequence >= decisions.size())
    evict_and_train(slot, page_lines, stats);

  auto& entry = decisions[slot];
  entry.context = artemis_active_mab_detail::feature_knowledge::encode(ip.to<uint64_t>(), record_page_access(page, offset));
  entry.sequence = sequence;
  entry.base_line = access.base_line;
  entry.offset = offset;
  by_page.emplace(entry.base_line, slot);
  ++stats.decisions;
  issue_predictions(slot, access, bandwidth, stats);
  ++sequence;
  if (!intern_->warmup)
    control.after_load();
  return metadata;
}

int artemis_active_mab::record_page_access(uint64_t page, int offset)
{
  auto entry = std::find_if(pages.begin(), pages.end(), [page](const auto& history) { return history.valid && history.page == page; });
  int delta = 0;
  if (entry == pages.end()) {
    entry = std::min_element(pages.begin(), pages.end(),
                             [](const auto& lhs, const auto& rhs) { return lhs.valid != rhs.valid ? !lhs.valid : lhs.last_seen < rhs.last_seen; });
  } else {
    delta = offset - entry->offset;
  }
  *entry = {page, sequence, offset, true};
  return delta;
}

void artemis_active_mab::prefetcher_final_stats()
{
  const auto report = [](const counters& stats) {
    return nlohmann::json{{"decisions", stats.decisions},
                          {"trained_decisions", stats.trained_decisions},
                          {"same_line_positive", stats.same_line_positive},
                          {"expired_samples", stats.expired_samples},
                          {"no_prefetch", stats.no_prefetch},
                          {"multiple_from_one_distance", stats.multiple_from_one_distance},
                          {"trained_samples", stats.trained_samples},
                          {"multi_distance_samples", stats.multi_distance_samples},
                          {"positive_updates", stats.positive_updates},
                          {"pq_rejected", stats.pq_rejected},
                          {"degree_selected", stats.degree_selected},
                          {"actual_issued_per_decision", stats.actual_issued_per_decision},
                          {"degree_selected_by_bandwidth", stats.degree_selected_by_bandwidth},
                          {"actual_issued_by_bandwidth", stats.actual_issued_by_bandwidth},
                          {"bandwidth_buckets", stats.bandwidth_buckets},
                          {"issued_by_distance", stats.issued_by_distance},
                          {"matches_by_distance", stats.matches_by_distance}};
  };
  const nlohmann::json stats{{"version", "artemis_active_mab"},
                             {"q_threshold", artemis_active_mab_params::q_threshold},
                             {"actions", artemis_active_mab_params::actions},
                             {"distance_upper", artemis_active_mab_params::distance_limits},
                             {"degree_by_bandwidth", artemis_active_mab_params::degree_by_bandwidth},
                             {"warmup", report(warmup_stats)},
                             {"roi", report(roi_stats)},
                             {"mab", control.summary()},
                             {"pending_at_end", outstanding.size()}};
  std::cout << "ARTEMIS_ACTIVE_MAB_STATS " << stats.dump() << '\n';
}
