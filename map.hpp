// map layout shared by chizu and bake
#pragma once
#include <cmath>
#include <cstdint>
#include <numbers>

struct Layer {
  double zoom;
  int w, h;
};
constexpr Layer kFar{4.5, 374, 440}, kNear{7, 2122, 2470};

struct Spot { double x, y; };

// web mercator at zoom 0, measured from the north-west corner of the map
inline Spot project(double lat, double lon) {
  const auto north = [](double d) { return std::asinh(std::tan(d * std::numbers::pi / 180)); };
  return {(lon - 122.8) / 360 * 256, (north(45.8) - north(lat)) / (2 * std::numbers::pi) * 256};
}
