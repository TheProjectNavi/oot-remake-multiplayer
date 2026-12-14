// SPDX-License-Identifier: GPL-3.0-or-later
// The kit's merge run hidden (coop_start_merge_os.cpp; v3 patch 0011's coop_merge_spawn moved into the module).
#ifndef COOP_START_MERGE_OS_H
#define COOP_START_MERGE_OS_H
#include <filesystem>
#include <string>
#include <vector>

namespace CoopStartMerge {

// python args..., stdin empty, stdout and stderr to out_path, no window. 1: it ran and ended (*code: its exit code);
// -1: ended at limit_ms; 0: it could not be started.
int Spawn(const std::string& python, const std::vector<std::string>& args, const std::filesystem::path& out_path,
          unsigned long limit_ms, unsigned long* code);

}  // namespace CoopStartMerge
#endif
