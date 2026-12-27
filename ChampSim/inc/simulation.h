#ifndef CHAMPSIM_SIMULATION_H
#define CHAMPSIM_SIMULATION_H

#include <vector>

#include "phase_info.h"
#include "window_stats.h"

namespace champsim
{
struct environment;
class tracereader;
std::vector<phase_stats> main(environment& env, std::vector<phase_info>& phases, std::vector<tracereader>& traces, const window_options& windows = {});
} // namespace champsim

#endif
