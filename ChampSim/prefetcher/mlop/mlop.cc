// SPDX-License-Identifier: Apache-2.0
// Adapted from jw38176/Margo_Artifact (db0b729), Copyright 2026 The Margo Authors.
// Standalone DPC4 integration with relative fill tiers and per-cache ROI counters.
#include "mlop.h"
#include "cache.h"

void mlop::prefetcher_initialize()
{
  const auto blocks_in_zone = static_cast<int>(PAGE_SIZE / BLOCK_SIZE);
  const auto blocks_in_cache = static_cast<int>(intern_->NUM_SET * intern_->NUM_WAY);
  const auto amt_size = std::max(16, 16 * blocks_in_cache / blocks_in_zone);

  // Never bypass the last cache. Collapse both tiers before duplicate filtering
  // so that a stronger prediction cannot re-issue an already local request.
  const bool last_level = intern_->NAME == "LLC";
  const double local_threshold = last_level ? mlop_space::NEXT_THRESH : mlop_space::LOCAL_THRESH;
  pf = std::make_unique<mlop_space::MLOP>(blocks_in_zone, amt_size, mlop_space::PREFETCH_DEGREE, mlop_space::NUM_UPDATES,
                                         local_threshold, mlop_space::NEXT_THRESH, mlop_space::DEBUG_LEVEL);
  std::cout << "[MLOP] " << intern_->NAME << " AMT entries=" << amt_size << " local_threshold=" << local_threshold
            << " next_level=" << (last_level ? "off" : "enabled") << '\n';
}

uint32_t mlop::prefetcher_cache_operate(champsim::address addr, champsim::address, uint8_t cache_hit, bool useful_prefetch,
                                        access_type type, uint32_t metadata_in)
{
  if (type != access_type::LOAD && type != access_type::PREFETCH)
    return metadata_in;

  const auto block = addr.to<uint64_t>() >> LOG2_BLOCK_SIZE;
  if (!cache_hit || useful_prefetch)
    pf->access(block);
  pf->mark(block, mlop_space::State::ACCESS);

  const auto has_capacity = [this] {
    const auto pq = intern_->get_pq_occupancy().back();
    return pq < intern_->PQ_SIZE && pq + intern_->get_mshr_occupancy() + 1 < intern_->get_mshr_size();
  };
  const auto issue = [this](uint64_t target, bool local, uint32_t metadata) {
    const bool issued = prefetch_line(champsim::address{target}, local, metadata);
    if (issued && !intern_->warmup)
      ++(local ? roi_local : roi_next);
    return issued;
  };
  pf->prefetch(block, has_capacity, issue);
  pf->track(block);
  return metadata_in;
}

uint32_t mlop::prefetcher_cache_fill(champsim::address, long, long, uint8_t, champsim::address evicted_addr, uint32_t metadata_in)
{
  if (evicted_addr != champsim::address{}) {
    const auto evicted = evicted_addr.to<uint64_t>() >> LOG2_BLOCK_SIZE;
    pf->mark(evicted, mlop_space::State::INIT);
    pf->track(evicted);
  }
  return metadata_in;
}

void mlop::prefetcher_final_stats()
{
  std::cout << "[MLOP] " << intern_->NAME << " ROI issued_local=" << roi_local << " issued_next=" << roi_next << '\n';
  pf->print_stats();
}
