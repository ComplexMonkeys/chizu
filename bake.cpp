// packs borders, relief and towns from raw/ into map.bin, only needed when the map itself changes
#include <png.h>
#include <zlib.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "map.hpp"

using std::string, std::string_view;

// elevation tiles, at the zoom level of the near layer
constexpr int kTile = 256, kTileX = 107, kTileY = 45, kTilesX = 10, kTilesY = 11;
constexpr int kHeightW = kTilesX * kTile, kHeightH = kTilesY * kTile;

struct Shape { int prefecture; std::vector<std::vector<Spot>> rings; };
struct Town { int people, prefecture; bool capital; double lat, lon; string kind, name; };

string read(const string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("cannot read " + path);
  return {std::istreambuf_iterator<char>(in), {}};
}

// takes only the rings out of a geojson file, for features the filter accepts
template <class Filter>
void loadShapes(const string& path, int prefecture, Filter wanted, std::vector<Shape>& shapes) {
  const string json = read(path);
  constexpr string_view mark = "\"Feature\"";
  for (size_t start = json.find(mark), end; start != string::npos; start = end) {
    end = json.find(mark, start + 1);
    const string_view feature = string_view(json).substr(start, end - start);
    const size_t coordinates = feature.find("\"coordinates\"");
    if (coordinates == string_view::npos || !wanted(feature)) continue;

    Shape shape{prefecture, {{}}};
    int closed = 0;
    for (const char* p = feature.data() + feature.find('[', coordinates); *p != '}'; ++p) {
      if (*p == ']') {
        // two in a row end a ring
        if (++closed == 2) shape.rings.emplace_back();
      } else if (*p == '-' || std::isdigit(uint8_t(*p))) {
        char* next;
        const double lon = std::strtod(p, &next), lat = std::strtod(next + 1, &next);
        shape.rings.back().push_back(project(lat, lon));
        closed = 0;
        p = next - 1;
      }
    }
    shapes.push_back(std::move(shape));
  }
}

// height in metres is packed into the colour channels
std::vector<double> loadHeights() {
  std::vector<double> heights(kHeightW * kHeightH);
  std::vector<uint8_t> rgb(kTile * kTile * 3);
  for (int ty = 0; ty < kTilesY; ++ty)
    for (int tx = 0; tx < kTilesX; ++tx) {
      const string path = std::format("raw/{}-{}.png", kTileX + tx, kTileY + ty);
      png_image image{};
      image.version = PNG_IMAGE_VERSION;
      if (!png_image_begin_read_from_file(&image, path.c_str()) || image.width != kTile || image.height != kTile) throw std::runtime_error("bad tile " + path);
      image.format = PNG_FORMAT_RGB;
      if (!png_image_finish_read(&image, nullptr, rgb.data(), 0, nullptr)) throw std::runtime_error("bad tile " + path);
      for (int i = 0; i < kTile * kTile; ++i)
        heights[(ty * kTile + i / kTile) * kHeightW + tx * kTile + i % kTile] = rgb[i * 3] * 256 + rgb[i * 3 + 1] + rgb[i * 3 + 2] / 256.0 - 32768;
    }
  return heights;
}

// even-odd scanline fill
void fill(std::vector<int>& grid, const Layer& layer, const Shape& shape) {
  const double scale = std::exp2(layer.zoom);
  std::vector<std::vector<double>> hits(layer.h);
  for (const auto& ring : shape.rings)
    for (size_t i = 0; i < ring.size(); ++i) {
      Spot a = ring[i], b = ring[(i + 1) % ring.size()];
      a = {a.x * scale, a.y * scale}, b = {b.x * scale, b.y * scale};
      if (a.y > b.y) std::swap(a, b);
      for (int y = std::max(0, int(std::ceil(a.y - 0.5))); y < std::min(layer.h, int(std::ceil(b.y - 0.5))); ++y)
        hits[y].push_back(a.x + (y + 0.5 - a.y) / (b.y - a.y) * (b.x - a.x));
    }
  for (int y = 0; y < layer.h; ++y) {
    std::ranges::sort(hits[y]);
    for (size_t i = 0; i + 1 < hits[y].size(); i += 2)
      for (int x = std::max(0, int(std::ceil(hits[y][i] - 0.5))); x < std::min(layer.w, int(std::ceil(hits[y][i + 1] - 0.5))); ++x) grid[y * layer.w + x] = shape.prefecture;
  }
}

// one byte per pixel: 0 = water, else (prefecture - 1) * 5 + shade + 1
string bake(const Layer& layer, double steep, const std::vector<Shape>& shapes, const std::vector<double>& heights) {
  const auto [zoom, w, h] = layer;
  std::vector<int> grid(w * h);
  for (const Shape& s : shapes) fill(grid, layer, s);

  // average height under each pixel
  const double size = std::exp2(kNear.zoom - zoom);
  const Spot corner{(122.8 + 180) / 360 * 256 * 128 - kTileX * kTile, (0.5 - std::asinh(std::tan(45.8 * std::numbers::pi / 180)) / (2 * std::numbers::pi)) * 256 * 128 - kTileY * kTile};
  std::vector<double> z(w * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int x0 = int(std::rint(corner.x + x * size)), x1 = int(std::rint(corner.x + (x + 1) * size));
      const int y0 = int(std::rint(corner.y + y * size)), y1 = int(std::rint(corner.y + (y + 1) * size));
      double sum = 0;
      for (int j = y0; j < y1; ++j) for (int i = x0; i < x1; ++i) sum += heights.at(j * kHeightW + i);
      z[y * w + x] = sum / ((x1 - x0) * (y1 - y0));
    }

  // neighbours past the edge repeat the edge
  const auto index = [&](int x, int y) { return std::clamp(y, 0, h - 1) * w + std::clamp(x, 0, w - 1); };

  // close thin gaps between neighbouring borders
  const std::vector<int> old = grid;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      int& here = grid[index(x, y)];
      if (here || z[index(x, y)] <= 2) continue;
      if (old[index(x - 1, y)] > 0 && old[index(x + 1, y)] > 0) here = old[index(x - 1, y)];
      else if (old[index(x, y - 1)] > 0 && old[index(x, y + 1)] > 0) here = old[index(x, y - 1)];
    }

  // light from the north-west, higher ground is brighter
  std::vector<double> smooth(w * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      for (int i = 0; i < 9; ++i) smooth[index(x, y)] += std::max(0.0, z[index(x + i % 3 - 1, y + i / 3 - 1)]) / 9;
  string out(w * h, 0);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int prefecture = grid[index(x, y)];
      if (prefecture <= 0) continue;
      const double slope = (smooth[index(x + 1, y)] - smooth[index(x - 1, y)] + smooth[index(x, y + 1)] - smooth[index(x, y - 1)]) / 2;
      const double light = 0.22 + std::clamp(0.5 + slope / steep, 0.0, 1.0) * 0.5 + std::min(smooth[index(x, y)] / 2600, 1.0) * 0.28;
      out[index(x, y)] = char((prefecture - 1) * 5 + std::clamp(int(light * 5), 0, 4) + 1);
    }
  return out;
}

// prefecture at a spot, or the nearest one when it lands just off the coast
int prefectureAt(const string& near, double lat, double lon) {
  const Spot s = project(lat, lon);
  const int px = int(s.x * 128), py = int(s.y * 128);
  for (int r = 0; r < 8; ++r)
    for (int y = std::max(0, py - r); y <= std::min(kNear.h - 1, py + r); ++y)
      for (int x = std::max(0, px - r); x <= std::min(kNear.w - 1, px + r); ++x)
        if (const int v = uint8_t(near[y * kNear.w + x])) return (v + 4) / 5;
  return 0;
}

// himimachi -> himi, but only when himi is a known name for it
string shortName(string name, const string& aliases) {
  for (const string_view end : {"-shi", "-machi", "-cho", "-mura", "-son"})
    if (name.ends_with(end)) return name.substr(0, name.size() - end.size());
  for (const string_view end : {"machi", "shi", "cho"})
    if (const string s = name.substr(0, name.size() - std::min(end.size(), name.size())); name.ends_with(end) && ("," + aliases + ",").contains("," + s + ",")) return s;
  return name;
}

// geonames columns: 2 ascii name, 3 aliases, 4 lat, 5 lon, 6 class, 7 code, 10 prefecture, 11 city or district, 14 population
using Row = std::vector<string>;

Row split(const string& text, char by) {
  Row out;
  std::istringstream in(text);
  for (string s; std::getline(in, s, by);) out.push_back(s);
  return out;
}

// lowercase letters only, so nasu-shiobara and nasushiobara are the same
string letters(string_view s) {
  string out;
  for (const char c : s) if (std::isalpha(uint8_t(c))) out += char(std::tolower(uint8_t(c)));
  return out;
}

// fuchu-shi -> fuchu and shi
std::pair<string, string> splitKind(const string& name) {
  const size_t at = name.find_last_of("- ");
  if (at != string::npos)
    for (const char* kind : {"shi", "machi", "cho", "mura", "son", "ku"}) if (letters(name.substr(at)) == kind) return {name.substr(0, at), kind};
  return {name, ""};
}

// prefecture names in order, then towns with the largest first
string loadTowns(const string& near) {
  std::vector<Row> settlements, areas;
  std::istringstream in(read("raw/JP.txt"));
  for (string line; std::getline(in, line);) {
    Row c = split(line, '\t');
    if (c.at(6) == "P") settlements.push_back(std::move(c));
    else if (c[6] == "A") areas.push_back(std::move(c));
  }

  const auto spot = [&](const Row& c) { return prefectureAt(near, std::stod(c[4]), std::stod(c[5])); };
  const auto capital = [](const Row& c) { return c[7] == "PPLA" || c[7] == "PPLC"; };
  std::map<string, int> prefectures;
  for (const Row& c : settlements) if (capital(c)) prefectures[c[10]] = spot(c);
  std::vector<string> names(47);
  for (const Row& c : areas) if (c[7] == "ADM1") names.at(prefectures.at(c[10]) - 1) = c[2].substr(0, c[2].find_first_of(" -"));

  std::vector<Town> towns;
  const auto add = [&](const Row& at, int people, bool isCapital, const string& kind, const string& name) {
    if (spot(at)) towns.push_back({people, prefectures.at(at[10]), isCapital, std::stod(at[4]), std::stod(at[5]), kind, name});
    else std::cerr << "skipped, not on the map: " << name << '\n';
  };

  std::map<string, std::vector<const Row*>> nearby;
  for (const Row& c : settlements) nearby[c[10]].push_back(&c);
  std::set<const Row*> merged;

  // every city, town and village, placed at the settlement with its name
  for (const Row& c : areas) {
    if (c[7] != "ADM2" && c[7] != "ADM3") continue;
    auto [name, kind] = splitKind(c[2]);
    const Row aliases = split(c[3], ',');
    for (size_t i = 0; kind.empty() && i < aliases.size(); ++i) kind = splitKind(aliases[i]).second;
    // wards count only in tokyo, elsewhere they are parts of a city
    if (kind.empty() || (kind == "ku" && c[7] == "ADM3")) continue;
    if (name.ends_with(" Town")) name.resize(name.size() - 5);

    const string key = letters(name);
    const Row* center = nullptr;
    int people = std::stoi(c[14]);
    std::pair best{false, -1};
    bool isCapital = false;
    for (const Row* s : nearby[c[10]]) {
      const double distance = std::hypot(std::stod((*s)[4]) - std::stod(c[4]), std::stod((*s)[5]) - std::stod(c[5]));
      const bool inside = (*s)[11] == c[11];
      if (!inside && distance > 0.1) continue;
      const string own = shortName((*s)[2], (*s)[3]);
      const bool same = letters(own) == key;
      if (!same && !(inside && std::ranges::contains(split((*s)[3], ','), key, letters))) continue;
      const int size = std::stoi((*s)[14]);
      // without a population and right in the middle, it only marks the area
      const std::pair rank{same && (size || distance > 0.04), size};
      if (same) merged.insert(s), isCapital |= capital(*s), name = own;
      if (rank > best) best = rank, center = s, people = std::max(people, size);
    }
    add(center ? *center : c, people, isCapital, kind, name);
  }

  // other settlements with a known population
  for (const Row& c : settlements)
    if (const int people = std::stoi(c[14]); !merged.contains(&c) && (people || c[7].starts_with("PPLA"))) add(c, people, capital(c), "-", shortName(c[2], c[3]));
  std::ranges::stable_sort(towns, std::greater{}, &Town::people);

  string out;
  for (const string& n : names) out += n + '\n';
  for (const Town& t : towns) out += std::format("{} {} {} {:.3f} {:.3f} {} {}\n", t.people, t.prefecture, int(t.capital), t.lat, t.lon, t.kind, t.name);
  std::cout << std::format("{} towns, {} capitals\n", towns.size(), std::ranges::count_if(towns, &Town::capital));
  return out;
}

int main() try {
  std::vector<Shape> shapes;
  for (int i = 1; i <= 47; ++i) loadShapes(std::format("raw/{:02}.json", i), i, [](string_view f) { return f.contains("\"N03_007\":\""); }, shapes);
  // lakes are drawn over the land
  loadShapes("raw/lakes.geojson", -1, [](string_view f) { return !f.contains("\"Reservoir\""); }, shapes);

  const std::vector<double> heights = loadHeights();
  string data = bake(kFar, 900, shapes, heights);
  const string near = bake(kNear, 790, shapes, heights);
  data += near + loadTowns(near);

  uLongf size = compressBound(data.size());
  string packed(size, 0);
  compress2(reinterpret_cast<Bytef*>(packed.data()), &size, reinterpret_cast<const Bytef*>(data.data()), data.size(), 9);
  const uint32_t full = uint32_t(data.size());
  std::ofstream out("map.bin", std::ios::binary);
  out.write(reinterpret_cast<const char*>(&full), 4).write(packed.data(), std::streamsize(size));
  if (!out.flush()) throw std::runtime_error("cannot write map.bin");
  std::cout << size / 1024 << " KB\n";
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
