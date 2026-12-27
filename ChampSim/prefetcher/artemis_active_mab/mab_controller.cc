#include "mab_controller.h"
#include "dpc_api.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <nlohmann/json.hpp>

namespace artemis_mab
{
namespace
{
double setting(const char* name, double fallback, double lo, double hi, bool integral = false)
{
  const char* text = std::getenv(name);
  if (!text)
    return fallback;
  char* end = nullptr;
  const double value = std::strtod(text, &end);
  if (end == text || *end || !std::isfinite(value) || value < lo || value > hi || (integral && std::floor(value) != value))
    throw std::invalid_argument(std::string("Invalid ") + name + "=" + text);
  return value;
}
} // namespace

void controller::initialize()
{
  length = static_cast<uint64_t>(setting("ARTEMIS_MAB_EPOCH", 800, 1, 1e12, true));
  gamma = setting("ARTEMIS_MAB_GAMMA", 0.99, 1e-6, 1);
  bonus = setting("ARTEMIS_MAB_EXPLORATION", 0.01, 0, 100);
  forced = static_cast<int>(setting("ARTEMIS_MAB_FORCE_ARM", -1, -1, masks.size()-1, true));
  seed = static_cast<unsigned>(setting("ARTEMIS_MAB_SEED", 1, 0, 4294967295.0, true));
  log_epochs = setting("ARTEMIS_MAB_LOG", 0, 0, 1, true) != 0;
  std::iota(order.begin(), order.end(), 0U);
  std::shuffle(order.begin(), order.end(), std::mt19937(seed));
  current = choose();
}

unsigned controller::choose()
{
  if (forced >= 0)
    return static_cast<unsigned>(forced);
  if (epochs < order.size())
    return order[epochs];
  // One feedback item is still in flight after the initial sweep.
  if (epochs == order.size())
    return order.front();
  const auto total = std::accumulate(weights.begin(), weights.end(), 0.0);
  for (unsigned i = 0; i < masks.size(); ++i)
    scores[i] = means[i] + bonus * std::sqrt(std::log(std::max(1.0, total)) / std::max(weights[i], 1e-5));
  return static_cast<unsigned>(std::max_element(scores.begin(), scores.end()) - scores.begin());
}

// Called after issuing for the current LLC demand LOAD. Even a no-issue
// decision counts. The next LOAD uses the newly selected arm.
void controller::after_load()
{
  if (++epoch_loads < length)
    return;
  const auto retired = static_cast<uint64_t>(get_phase_retired_insts(0));
  close_epoch(retired);
  epoch_loads = 0;
}

void controller::close_epoch(uint64_t inst)
{
  const auto arm = current;
  const bool measurable = cycles > start_cycle && inst > start_inst;
  const double ipc = measurable ? static_cast<double>(inst - start_inst) / (cycles - start_cycle) : 0.0;
  ++completed[arm];
  ++epochs;
  for (auto& weight : weights)
    weight *= gamma;

  // Credit only the previous completed epoch, with its original arm.
  if (pending.valid) {
    const auto i = pending.arm;
    means[i] += (pending.ipc / norm - means[i]) / (weights[i] + 1.0);
    weights[i] += 1.0;
    ++updated[i];
    if (forced < 0 && epochs == masks.size() + 1) {
      norm = std::accumulate(means.begin(), means.end(), 0.0) / masks.size();
      if (norm <= 0)
        norm = 1.0;
      for (auto& mean : means)
        mean /= norm;
    }
  }
  current = choose();
  if (log_epochs) {
    const nlohmann::json row{{"epoch", epochs}, {"llc_loads", epoch_loads}, {"measurable", measurable}, {"instr_begin", start_inst}, {"instr_end", inst}, {"cycles", cycles-start_cycle},
                             {"arm", arm}, {"mask", masks[arm]}, {"ipc", ipc}, {"next_arm", current},
                             {"credited_arm", pending.valid ? static_cast<int>(pending.arm) : -1},
                             {"credited_ipc", pending.ipc}, {"normalizer", norm}, {"means", means}, {"weights", weights},
                             {"ucb", forced < 0 && epochs > masks.size() ? nlohmann::json(scores) : nlohmann::json(nullptr)}};
    std::cout << "ARTEMIS_MAB_EPOCH " << row.dump() << '\n';
  }
  pending = {arm, ipc, measurable};
  start_cycle = cycles;
  start_inst = inst;
}

nlohmann::json controller::summary() const
{
  return {{"epoch_llc_loads", length}, {"partial_llc_loads", epoch_loads}, {"gamma", gamma}, {"exploration", bonus}, {"seed", seed}, {"forced_arm", forced},
          {"masks", masks}, {"initial_order", order}, {"completed_epochs", epochs}, {"completed_by_arm", completed},
          {"updates_by_arm", updated}, {"decisions_by_arm", loads}, {"issued_by_arm", issued}, {"candidates_by_arm", candidates},
          {"degree_selected_actual", degree_matrix}, {"means", means}, {"weights", weights}, {"normalizer", norm},
          {"cycles", cycles}, {"partial_cycles", cycles-start_cycle}, {"pending_arm", pending.valid ? static_cast<int>(pending.arm) : -1}};
}
} // namespace artemis_mab
