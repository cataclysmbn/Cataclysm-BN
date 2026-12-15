#pragma once

#include <string>
#include <vector>

/// True if `path` ends with `.json` or `.jsonc`.
auto is_json_file(const std::string& path) -> bool;

/// Lists the `.json` and `.jsonc` files under `root_path`.
auto get_json_files(const std::string& root_path, bool recursive_search = true)
    -> std::vector<std::string>;
