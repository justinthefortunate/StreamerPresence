#pragma once
#include "update_policy.hpp"
#include <filesystem>
#include <stop_token>
namespace sp::updates {
std::optional<Release> check(std::stop_token stop);
std::filesystem::path download(const Release& release,std::stop_token stop);
}
