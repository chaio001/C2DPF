#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <nlohmann/json_fwd.hpp>

namespace artemis_mab
{
// Bit d enables predictions from distance learner d. Training is unconditional.
inline constexpr std::array<unsigned, 7> masks{0, 1, 2, 4, 8, 3, 15};
using values = std::array<double, masks.size()>;
using counts = std::array<uint64_t, masks.size()>;

class controller
{
  uint64_t length = 800, epoch_loads = 0, cycles = 0, start_cycle = 0, start_inst = 0, epochs = 0;
  double gamma = 0.99, bonus = 0.01, norm = 1.0;
  int forced = -1;
  unsigned seed = 1;
  bool log_epochs = false;
  std::array<unsigned, masks.size()> order{};
  unsigned current = 0;
  struct feedback {
    unsigned arm = 0;
    double ipc = 0;
    bool valid = false;
  } pending;
  values means{}, weights{}, scores{};
  counts completed{}, updated{}, loads{}, issued{}, candidates{};
  std::array<counts, 7> degree_matrix{};
  unsigned choose();
  void close_epoch(uint64_t inst);

public:
  void initialize();
  unsigned mask(bool warmup) const { return warmup && forced < 0 ? masks.back() : masks[current]; }
  void tick() { ++cycles; }
  void after_load();
  void record(std::size_t count, std::size_t limit, std::size_t actual)
  {
    ++loads[current];
    issued[current] += actual;
    candidates[current] += count;
    ++degree_matrix[limit][actual];
  }
  nlohmann::json summary() const;
};
} // namespace artemis_mab
