// Derived from DPC4 Pythia (Rahul Bera, SAFARI Research Group).
#include "artemis_active_distance.h"

#include <algorithm>
#include <iostream>
#include <nlohmann/json.hpp>

#include "cache.h"
#include "dpc_api.h"

#include <charconv>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

namespace
{
auto read_ranges()
{
  const char* env = std::getenv("ARTEMIS_DISTANCE");
  std::string_view input = env ? env : "0,7,8,15,16,31,32,63,64,127,128,255";
  std::vector<std::array<unsigned, 2>> result;
  const auto invalid = [] {
    throw std::invalid_argument("ARTEMIS_DISTANCE expects ordered, disjoint inclusive pairs in 0..255, e.g. 0,7,16,31");
  };
  std::array<unsigned, 2> pair{};
  unsigned side = 0;
  for (;;) {
    const auto comma = input.find(',');
    const auto token = input.substr(0, comma);
    const auto end = token.data() + token.size();
    auto parsed = std::from_chars(token.data(), end, pair[side]);
    if (parsed.ec != std::errc{} || parsed.ptr != end || pair[side] >= artemis_active_distance_params::max_ranges)
      invalid();
    if (side == 1) {
      if (pair[0] > pair[1] || (!result.empty() && pair[0] <= result.back()[1]))
        invalid();
      result.push_back(pair);
    }
    side ^= 1;
    if (comma == input.npos)
      break;
    input.remove_prefix(comma + 1);
  }
  if (side != 0)
    invalid();
  return result;
}
} // namespace

void artemis_active_distance::prefetcher_initialize()
{
  ranges = read_ranges();
  age_to_range.fill(ranges.size());
  for (std::size_t d = 0; d < ranges.size(); ++d)
    for (unsigned age = ranges[d][0]; age <= ranges[d][1]; ++age)
      age_to_range[age] = d;
  distance_learners.resize(ranges.size());
  for (auto* stats : {&warmup_stats, &roi_stats}) {
    stats->issued_by_distance.resize(ranges.size());
    stats->matches_by_distance.resize(ranges.size());
    stats->positive_updates.resize(ranges.size());
  }
  decisions.resize(artemis_active_distance_params::tracking_capacity);
  by_page.reserve(decisions.size());
  outstanding.reserve(decisions.size() * (artemis_active_distance_params::max_degree + 1));
}

uint32_t artemis_active_distance::prefetcher_cache_operate(champsim::address address, champsim::address ip, uint8_t, bool, access_type type, uint32_t metadata)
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

  // The oldest entry can still match at age 255 if configured on its eviction LOAD.
  observe_load(access, stats);
  outstanding.erase(line);
  const auto slot = static_cast<std::size_t>(sequence % decisions.size());
  if (sequence >= decisions.size())
    evict_and_train(slot, page_lines, stats);

  auto& entry = decisions[slot];
  entry.context = artemis_active_distance_detail::feature_knowledge::encode(ip.to<uint64_t>(), record_page_access(page, offset));
  entry.sequence = sequence;
  entry.base_line = access.base_line;
  entry.offset = offset;
  by_page.emplace(entry.base_line, slot);
  ++stats.decisions;
  issue_predictions(slot, access, bandwidth, stats);
  ++sequence;
  return metadata;
}

int artemis_active_distance::record_page_access(uint64_t page, int offset)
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

void artemis_active_distance::prefetcher_final_stats()
{
  const auto report = [](const counters& stats) {
    return nlohmann::json{{"decisions", stats.decisions},
                          {"trained_decisions", stats.trained_decisions},
                          {"same_line_positive", stats.same_line_positive},
                          {"expired_samples", stats.expired_samples},
                          {"no_prefetch", stats.no_prefetch},
                          {"legal_offsets", stats.legal_offsets},
                          {"above_threshold", stats.above_threshold},
                          {"eligible", stats.eligible},
                          {"selected", stats.selected},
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
  const nlohmann::json stats{{"version", "artemis_active_distance"},
                             {"q_threshold", artemis_active_distance_params::q_threshold},
                             {"actions", artemis_active_distance_params::actions},
                             {"distance_ranges", ranges},
                             {"tracking_capacity", decisions.size()},
                             {"degree_by_bandwidth", artemis_active_distance_params::degree_by_bandwidth},
                             {"warmup", report(warmup_stats)},
                             {"roi", report(roi_stats)},
                             {"pending_at_end", outstanding.size()}};
  std::cout << "ARTEMIS_ACTIVE_DISTANCE_STATS " << stats.dump() << '\n';
}
