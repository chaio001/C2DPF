#ifndef CHAMPSIM_WINDOW_STATS_H
#define CHAMPSIM_WINDOW_STATS_H

#include <cstdint>
#include <fstream>
#include <memory>
#include <ostream>
#include <string>

#include "cache_stats.h"

class O3_CPU;
class CACHE;
class MEMORY_CONTROLLER;

namespace champsim
{
struct environment;

struct window_options {
  uint64_t instructions = 0; // Zero disables collection.
  std::string output;
  std::string cache_name; // Empty selects the unique cache connected directly to DRAM.
};

struct window_snapshot {
  uint64_t instructions = 0;
  uint64_t cycles = 0;
  cache_stats cache;
  uint64_t dram_reads = 0;
  uint64_t dram_writes = 0;
};

// Pure boundary/delta logic, independent of the simulator and of heartbeat output.
class instruction_windows
{
  std::ostream& output;
  uint64_t interval;
  uint64_t next_end;
  uint64_t index = 0;
  std::string phase;
  window_snapshot previous;

  void write(const window_snapshot& current, bool partial);

public:
  instruction_windows(std::ostream& stream, uint64_t instructions, std::string phase_name, window_snapshot initial);
  [[nodiscard]] bool ready(uint64_t retired) const { return retired >= next_end && retired > previous.instructions; }
  void sample(const window_snapshot& current);
  void finish(const window_snapshot& current);
};

class window_collector
{
  O3_CPU* cpu = nullptr;
  CACHE* cache = nullptr;
  MEMORY_CONTROLLER* dram = nullptr;
  window_options options;
  std::ofstream output;
  std::unique_ptr<instruction_windows> windows;
  std::string phase;
  uint64_t phase_begin_retired = 0;
  uint64_t phase_begin_cycle = 0;

  [[nodiscard]] window_snapshot snapshot() const;
  void write_metadata(bool complete) const;

public:
  window_collector(environment& env, window_options opts);
  void begin_phase(const std::string& name);
  void sample();
  void finish();
};
} // namespace champsim

#endif
