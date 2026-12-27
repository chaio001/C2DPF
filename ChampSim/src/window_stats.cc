#include "window_stats.h"

#include <algorithm>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <utility>
#include <nlohmann/json.hpp>

#include "environment.h"

namespace
{
// CSV strings must remain valid even for user-specified phase names.
std::string csv_string(const std::string& value)
{
  std::string result = "\"";
  for (const auto ch : value) {
    if (ch == '"')
      result += '"';
    result += ch;
  }
  return result + '"';
}

std::filesystem::path metadata_path(const std::string& output)
{
  auto path = std::filesystem::path{output};
  path.replace_extension(".meta.json");
  return path;
}
} // namespace

namespace champsim
{
instruction_windows::instruction_windows(std::ostream& stream, uint64_t instructions, std::string phase_name, window_snapshot initial)
    : output(stream), interval(instructions), next_end(instructions), phase(std::move(phase_name)), previous(std::move(initial))
{
  if (interval == 0)
    throw std::invalid_argument("window instruction interval must be positive");
  output << "schema_version,phase,window_id,partial,target_instr_end,instr_begin,instr_end,cycle_begin,cycle_end,retired_instructions,cycles,ipc,"
            "llc_out_load,llc_out_rfo,llc_out_prefetch,llc_out_writeback,llc_out_translation,llc_out_total,llc_out_instruction_load,"
            "pf_requested,pf_enqueued,pf_useful,pf_useless,pf_fill,dram_bus_reads,dram_bus_writes\n";
  output.flush();
  if (!output)
    throw std::runtime_error("cannot write window CSV header");
}

void instruction_windows::write(const window_snapshot& current, bool partial)
{
  if (current.instructions < previous.instructions || current.cycles < previous.cycles || current.dram_reads < previous.dram_reads
      || current.dram_writes < previous.dram_writes)
    throw std::logic_error("window counters moved backwards within a phase");
  const auto& now = current.cache;
  const auto& before = previous.cache;
  for (std::size_t i = 0; i < now.outgoing.size(); ++i) {
    if (now.outgoing[i] < before.outgoing[i])
      throw std::logic_error("cache outgoing counters moved backwards within a phase");
  }
  if (now.outgoing_instr_load < before.outgoing_instr_load || now.pf_requested < before.pf_requested || now.pf_issued < before.pf_issued
      || now.pf_useful < before.pf_useful || now.pf_useless < before.pf_useless || now.pf_fill < before.pf_fill)
    throw std::logic_error("cache prefetch counters moved backwards within a phase");
  const auto retired = current.instructions - previous.instructions;
  const auto cycles = current.cycles - previous.cycles;
  const auto delta = current.cache - previous.cache;
  output << "1," << csv_string(phase) << ',' << index++ << ',' << (partial ? 1 : 0) << ',' << next_end << ',' << previous.instructions << ','
         << current.instructions << ',' << previous.cycles << ',' << current.cycles << ',' << retired << ',' << cycles << ',';
  if (cycles != 0)
    output << std::setprecision(17) << static_cast<double>(retired) / static_cast<double>(cycles);
  for (const auto count : delta.outgoing)
    output << ',' << count;
  output << ',' << std::accumulate(delta.outgoing.begin(), delta.outgoing.end(), uint64_t{0}) << ',' << delta.outgoing_instr_load << ',' << delta.pf_requested
         << ',' << delta.pf_issued << ',' << delta.pf_useful << ',' << delta.pf_useless << ',' << delta.pf_fill << ','
         << current.dram_reads - previous.dram_reads << ',' << current.dram_writes - previous.dram_writes << '\n';
  output.flush();
  if (!output)
    throw std::runtime_error("cannot write window CSV row");
  previous = current;
}

void instruction_windows::sample(const window_snapshot& current)
{
  if (ready(current.instructions)) {
    write(current, false);
    // Retire can cross a threshold by a few instructions. Keep targets anchored to
    // k * interval; never alter execution or invent sub-cycle event attribution.
    const auto remaining = std::numeric_limits<uint64_t>::max() - current.instructions;
    const auto advance = interval - current.instructions % interval;
    next_end = advance > remaining ? std::numeric_limits<uint64_t>::max() : current.instructions + advance;
  }
}

void instruction_windows::finish(const window_snapshot& current)
{
  sample(current);
  if (current.cycles != previous.cycles || current.instructions != previous.instructions)
    write(current, true);
}

window_collector::window_collector(environment& env, window_options opts) : options(std::move(opts))
{
  auto cpus = env.cpu_view();
  if (cpus.size() != 1)
    throw std::invalid_argument("instruction-window statistics currently require a single-core configuration");
  if (options.instructions == 0 || options.output.empty())
    throw std::invalid_argument("window interval and output must both be specified");
  cpu = &cpus.front().get();
  dram = &env.dram_view();
  for (CACHE& candidate : env.cache_view()) {
    const auto& upstreams = dram->upstream_channels();
    const bool connected = std::find(upstreams.begin(), upstreams.end(), candidate.lower_level) != upstreams.end();
    if (connected && (options.cache_name.empty() || candidate.NAME == options.cache_name)) {
      if (cache != nullptr)
        throw std::invalid_argument("multiple caches connect to DRAM; select one with --window-cache");
      cache = &candidate;
    }
  }
  if (cache == nullptr)
    throw std::invalid_argument("no matching cache directly connected to DRAM for window collection");
  if (std::filesystem::exists(options.output) || std::filesystem::exists(metadata_path(options.output)))
    throw std::runtime_error("window output already exists: " + options.output);
  output.exceptions(std::ios::failbit | std::ios::badbit);
  output.open(options.output);
  write_metadata(false);
}

window_snapshot window_collector::snapshot() const
{
  window_snapshot result;
  result.instructions = static_cast<uint64_t>(cpu->sim_instr());
  result.cycles = static_cast<uint64_t>(cpu->sim_cycle());
  result.cache = cache->sim_stats;
  for (const auto& channel : dram->channels) {
    result.dram_reads += uint64_t{channel.sim_stats.RQ_ROW_BUFFER_HIT} + channel.sim_stats.RQ_ROW_BUFFER_MISS;
    result.dram_writes += uint64_t{channel.sim_stats.WQ_ROW_BUFFER_HIT} + channel.sim_stats.WQ_ROW_BUFFER_MISS;
  }
  return result;
}

void window_collector::write_metadata(bool complete) const
{
  nlohmann::json metadata = {
      {"schema_version", 1},
      {"complete", complete},
      {"window_instructions", options.instructions},
      {"cpu", cpu->cpu},
      {"cache", cache->NAME},
      {"block_size_bytes", BLOCK_SIZE},
      {"cpu_clock_period_ps", cpu->clock_period.count()},
      {"phase", phase},
      {"phase_begin_retired_instructions", phase_begin_retired},
      {"phase_begin_cpu_cycle", phase_begin_cycle},
      {"warmup_included", false},
      {"sampling", "after all operables complete do_cycle; phase-relative instruction and CPU-cycle boundaries"},
      {"outgoing_counting", "successful cache-to-DRAM-channel queue admission; excludes queue-full retries and cache MSHR merges"},
      {"load_instruction_subset", "llc_out_instruction_load is a subset of llc_out_load"},
      {"dram_counting", "system-wide transactions assigned to data bus, aggregated over all DRAM channels; not LLC request arrivals"},
      {"prefetch_counting", "pf_enqueued is internal PQ acceptance; useful/useless are events in this window, not accuracy for this cohort"},
      {"boundary_policy", "targets remain k*interval; actual retired boundaries can overshoot due to batch retirement; final remainder is partial"}};
  std::ofstream stream;
  stream.exceptions(std::ios::failbit | std::ios::badbit);
  stream.open(metadata_path(options.output));
  stream << metadata.dump(2) << '\n';
  stream.close();
}

void window_collector::begin_phase(const std::string& name)
{
  if (windows)
    throw std::logic_error("window collector supports one measurement phase per output file");
  phase = name;
  phase_begin_retired = static_cast<uint64_t>(cpu->num_retired);
  phase_begin_cycle = static_cast<uint64_t>(cpu->current_time.time_since_epoch() / cpu->clock_period);
  windows = std::make_unique<instruction_windows>(output, options.instructions, phase, snapshot());
  write_metadata(false);
}

void window_collector::sample()
{
  // Copy the cache's counters only when closing a window, not every simulated cycle.
  if (windows->ready(static_cast<uint64_t>(cpu->sim_instr())))
    windows->sample(snapshot());
}

void window_collector::finish()
{
  windows->finish(snapshot());
  output.close();
  write_metadata(true);
}
} // namespace champsim
