#pragma once
#include <vector>
#include <utility>
#include "constants.hpp"

enum Color {RED, GREEN, BLUE};

int get_color_index(int r, int g, int b);
// Returns pairs of (color, pixel_count) sorted most-dominant first.
std::vector<std::pair<color_t, int>> get_palette_cpp(uint8_t* data, int width, int height, int color_count, int quality);
