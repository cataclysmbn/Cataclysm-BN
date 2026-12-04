#pragma once

#include "ui/color.h"

#include <string>

auto trunc_ellipse(const std::string& input, unsigned int trunc) -> std::string;

auto color_compare_base(int base, int value) -> nc_color;

auto value_trimmed(int value, int maximum = 100) -> std::string;

auto focus_color(int focus) -> nc_color;
