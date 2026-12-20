// map layout shared by chizu and bake
#pragma once
#include <cmath>
#include <cstdint>
#include <numbers>

struct Layer {
  double zoom;
  int w, h;
};
// zoom steps from the whole map to single towns
constexpr Layer kLayers[] = {{4.5, 374, 440}, {6, 1061, 1235}, {7, 2122, 2470}, {8, 4244, 4940}, {9, 8488, 9880}};

// map.bin holds every layer in squares, so only the ones on screen need unpacking
// it starts with the size of the town list and where each part starts
// after the layers come the town borders of the closest one, the town list is last
constexpr int kSquare = 256;
constexpr int squares(int pixels) { return (pixels + kSquare - 1) / kSquare; }

struct Spot { double x, y; };

// web mercator at zoom 0, measured from the north-west corner of the map
inline double north(double lat) { return std::asinh(std::tan(lat * std::numbers::pi / 180)); }
inline Spot project(double lat, double lon) { return {(lon - 122.8) / 360 * 256, (north(45.8) - north(lat)) / (2 * std::numbers::pi) * 256}; }
inline double longitude(double x) { return x / 256 * 360 + 122.8; }
inline double latitude(double y) { return std::atan(std::sinh(north(45.8) - y / 256 * 2 * std::numbers::pi)) * 180 / std::numbers::pi; }
