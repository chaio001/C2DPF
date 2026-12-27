// Derived from DPC4 Pythia (Rahul Bera, SAFARI Research Group).
#include "artemis.h"

#include <algorithm>
#include <iostream>
#include <nlohmann/json.hpp>

#include "cache.h"
#include "dpc_api.h"

void artemis::prefetcher_initialize()
{
  decisions.resize(artemis_params::tracking_capacity);
  pending.reserve(artemis_params::tracking_capacity * (artemis_params::max_degree + 1));
}

uint32_t artemis::prefetcher_cache_operate(champsim::address address, champsim::address ip, uint8_t, bool, access_type type, uint32_t metadata)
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
  observe_load(line, stats);
  const auto slot = static_cast<std::size_t>(sequence % decisions.size());
  if (sequence >= decisions.size())
    evict_and_train(slot, bandwidth, stats);

  auto& entry = decisions[slot];
  entry.context = artemis_detail::feature_knowledge::encode(ip.to<uint64_t>(), record_page_access(page, offset));
  entry.sequence = sequence;
  ++stats.decisions;
  issue_predictions(slot, access, bandwidth, stats);
  ++sequence;
  return metadata;
}

int artemis::record_page_access(uint64_t page, int offset)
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

void artemis::prefetcher_final_stats()
{
  const auto report = [](const counters& stats) {
    return nlohmann::json{{"decisions", stats.decisions},
                          {"shadow_samples", stats.shadow_samples},
                          {"matched_shadow", stats.matched_shadow},
                          {"expired_samples", stats.expired_samples},
                          {"no_prefetch", stats.no_prefetch},
                          {"trained_no_prefetch", stats.trained_no_prefetch},
                          {"trained_samples", stats.trained_samples},
                          {"multi_distance_samples", stats.multi_distance_samples},
                          {"positive_updates", stats.positive_updates},
                          {"pq_rejected", stats.pq_rejected},
                          {"bandwidth_buckets", stats.bandwidth_buckets},
                          {"issued_by_distance", stats.issued_by_distance},
                          {"matches_by_distance", stats.matches_by_distance}};
  };
  const nlohmann::json stats{{"q_threshold", artemis_params::q_threshold},
                             {"actions", artemis_params::actions},
                             {"distance_upper", artemis_params::distance_limits},
                             {"degree_by_bandwidth", artemis_params::degree_by_bandwidth},
                             {"warmup", report(warmup_stats)},
                             {"roi", report(roi_stats)},
                             {"pending_at_end", pending.size()}};
  std::cout << "ARTEMIS_STATS " << stats.dump() << '\n';
}
