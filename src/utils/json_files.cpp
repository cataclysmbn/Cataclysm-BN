#include "utils/json_files.h"

#include "utils/filesystem.h"

#include <ranges>

auto is_json_file(const std::string& path) -> bool {
    return path.ends_with(".json") || path.ends_with(".jsonc");
}

auto get_json_files(const std::string& root_path, const bool recursive_search)
    -> std::vector<std::string> {
    return get_files_from_path(".json", root_path, recursive_search)
         | std::views::filter(is_json_file) | std::ranges::to<std::vector>();
}
