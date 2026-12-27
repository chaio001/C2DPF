// Derived from DPC4 Pythia (Rahul Bera, SAFARI Research Group).
#ifndef ARTEMIS_ACTIVE_MAB_PREFETCHER_H
#define ARTEMIS_ACTIVE_MAB_PREFETCHER_H

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "artemis_active_mab_params.h"
#include "champsim.h"
#include "feature_knowledge.h"
#include "modules.h"
#include "mab_controller.h"

struct artemis_active_mab : champsim::modules::prefetcher {
  using champsim::modules::prefetcher::prefetcher;

  void prefetcher_initialize();
  void prefetcher_cycle_operate();
  uint32_t prefetcher_cache_operate(champsim::address address, champsim::address ip, uint8_t cache_hit, bool useful_prefetch, access_type type,
                                    uint32_t metadata);
  void prefetcher_final_stats();

private:
  // All LOADs, including those that issue nothing, share one global age clock.
  struct decision {
    artemis_active_mab_detail::feature_context context{};
    uint64_t sequence = 0;
    uint64_t base_line = 0;
    int offset = 0;
    std::array<std::bitset<artemis_active_mab_params::distance_count>, artemis_active_mab_params::action_count> matches{};
    // Issue suppression is separate from labeling.
    std::array<uint64_t, artemis_active_mab_params::max_degree> issued{};
    std::size_t issued_count = 0;
  };

  struct page_history {
    uint64_t page = 0;
    uint64_t last_seen = 0;
    int offset = 0;
    bool valid = false;
  };

  struct page_access {
    uint64_t base_line;
    int offset;
    int page_lines;

    bool legal(int delta) const { return delta >= -offset && delta < page_lines - offset; }
    uint64_t target_line(std::size_t action) const { return base_line + static_cast<uint64_t>(offset + artemis_active_mab_params::actions[action]); }
  };

  struct counters {
    uint64_t decisions = 0;
    uint64_t trained_decisions = 0;
    uint64_t same_line_positive = 0;
    uint64_t expired_samples = 0;
    uint64_t no_prefetch = 0;
    uint64_t multiple_from_one_distance = 0;
    uint64_t trained_samples = 0;
    uint64_t multi_distance_samples = 0;
    uint64_t pq_rejected = 0;
    std::array<uint64_t, artemis_active_mab_params::max_degree + 1> degree_selected{};
    std::array<uint64_t, artemis_active_mab_params::max_degree + 1> actual_issued_per_decision{};
    std::array<std::array<uint64_t, artemis_active_mab_params::max_degree + 1>, artemis_active_mab_params::degree_by_bandwidth.size()> degree_selected_by_bandwidth{};
    std::array<std::array<uint64_t, artemis_active_mab_params::max_degree + 1>, artemis_active_mab_params::degree_by_bandwidth.size()> actual_issued_by_bandwidth{};
    std::array<uint64_t, artemis_active_mab_params::degree_by_bandwidth.size()> bandwidth_buckets{};
    std::array<uint64_t, artemis_active_mab_params::distance_count> issued_by_distance{};
    std::array<uint64_t, artemis_active_mab_params::distance_count> matches_by_distance{};
    std::array<uint64_t, artemis_active_mab_params::distance_count> positive_updates{};
  };

  // Learners share the LOAD history and feature encoding, but never Q values.
  std::array<artemis_active_mab_detail::feature_knowledge, artemis_active_mab_params::distance_count> distance_learners;
  std::vector<decision> decisions;
  std::unordered_multimap<uint64_t, std::size_t> by_page;
  std::unordered_map<uint64_t, uint64_t> outstanding; // line -> issuing sequence
  std::array<page_history, artemis_active_mab_params::page_history_size> pages{};
  uint64_t sequence = 0;
  artemis_mab::controller control;
  counters warmup_stats{}, roi_stats{};

  int record_page_access(uint64_t page, int offset);
  void observe_load(const page_access& access, counters& stats);
  void evict_and_train(std::size_t slot, int page_lines, counters& stats);
  void issue_predictions(std::size_t slot, const page_access& access, uint8_t bandwidth, counters& stats);
};

#endif
