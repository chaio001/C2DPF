// Derived from DPC4 Pythia (Rahul Bera, SAFARI Research Group).
#ifndef ARTEMIS_PREFETCHER_H
#define ARTEMIS_PREFETCHER_H

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <random>
#include <unordered_map>
#include <vector>

#include "artemis_params.h"
#include "champsim.h"
#include "feature_knowledge.h"
#include "modules.h"

struct artemis : champsim::modules::prefetcher {
  using champsim::modules::prefetcher::prefetcher;

  void prefetcher_initialize();
  uint32_t prefetcher_cache_operate(champsim::address address, champsim::address ip, uint8_t cache_hit, bool useful_prefetch, access_type type,
                                    uint32_t metadata);
  void prefetcher_final_stats();

private:
  enum class sample_kind { issued, shadow };

  struct sample {
    uint64_t line = 0;
    std::size_t action = 0;
    sample_kind kind = sample_kind::shadow;
    std::bitset<artemis_params::distance_count> matches{};
  };

  struct decision {
    artemis_detail::feature_context context{};
    uint64_t sequence = 0;
    bool chose_no_prefetch = false;
    // Each LOAD can issue up to max_degree requests and observe one extra offset.
    std::array<sample, artemis_params::max_degree + 1> samples{};
    std::size_t size = 0;
  };

  // Indices remain valid across moves of the prefetcher. A slot is reused
  // only after its outstanding samples have been removed from the index.
  struct sample_ref {
    std::size_t slot;
    std::size_t index;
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

    bool legal(int delta) const { return delta != 0 && delta >= -offset && delta < page_lines - offset; }
    uint64_t target_line(std::size_t action) const { return base_line + static_cast<uint64_t>(offset + artemis_params::actions[action]); }
  };

  struct counters {
    uint64_t decisions = 0;
    uint64_t shadow_samples = 0;
    uint64_t matched_shadow = 0;
    uint64_t expired_samples = 0;
    uint64_t no_prefetch = 0;
    uint64_t trained_no_prefetch = 0;
    uint64_t trained_samples = 0;
    uint64_t multi_distance_samples = 0;
    uint64_t pq_rejected = 0;
    std::array<uint64_t, artemis_params::degree_by_bandwidth.size()> bandwidth_buckets{};
    std::array<uint64_t, artemis_params::distance_count> issued_by_distance{};
    std::array<uint64_t, artemis_params::distance_count> matches_by_distance{};
    std::array<uint64_t, artemis_params::distance_count> positive_updates{};
  };

  // Learners share the LOAD history and feature encoding, but never Q values.
  std::array<artemis_detail::feature_knowledge, artemis_params::distance_count> distance_learners;
  std::vector<decision> decisions;
  std::unordered_multimap<uint64_t, sample_ref> pending;
  std::array<page_history, artemis_params::page_history_size> pages{};
  uint64_t sequence = 0;
  std::mt19937 random{artemis_params::sampling_seed};
  counters warmup_stats{}, roi_stats{};

  int record_page_access(uint64_t page, int offset);
  void observe_load(uint64_t line, counters& stats);
  void evict_and_train(std::size_t slot, uint8_t bandwidth, counters& stats);
  void track(std::size_t slot, uint64_t line, std::size_t action, sample_kind kind);
  bool has_issued_prediction(uint64_t line) const;
  void issue_predictions(std::size_t slot, const page_access& access, uint8_t bandwidth, counters& stats);
};

#endif
