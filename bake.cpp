// packs borders, relief and towns from raw/ into map.bin, only needed when the map itself changes
#include <png.h>
#include <zlib.h>

#include <algorithm>
#include <bit>
#include <cstring>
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

// towns are placed with this one
constexpr Layer kNear = kLayers[2];

// elevation tiles, at the closest zoom level
constexpr int kTile = 256, kTileX = 428, kTileY = 180, kTilesX = 40, kTilesY = 44;
constexpr int kHeightW = kTilesX * kTile, kHeightH = kTilesY * kTile;

// areas are prefecture * 256 + town, lakes count down from -1
struct Shape { int area; std::vector<std::vector<Spot>> rings; };
struct Town { int people, prefecture, area; bool capital; double lat, lon; string kind, name; };

string read(const string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("cannot read " + path);
  return {std::istreambuf_iterator<char>(in), {}};
}

// takes only the rings out of a geojson file, areaOf gives the area of a feature or 0 to skip it
template <class AreaOf>
void loadShapes(const string& path, AreaOf areaOf, std::vector<Shape>& shapes) {
  const string json = read(path);
  constexpr string_view mark = "\"Feature\"";
  for (size_t start = json.find(mark), end; start != string::npos; start = end) {
    end = json.find(mark, start + 1);
    const string_view feature = string_view(json).substr(start, end - start);
    const size_t coordinates = feature.find("\"coordinates\"");
    const int area = coordinates == string_view::npos ? 0 : areaOf(feature);
    if (!area) continue;

    Shape shape{area, {{}}};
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

// lakes from a shapefile
void loadLakes(const string& path, std::vector<Shape>& shapes) {
  const string file = read(path);
  const auto number = [&]<class T>(size_t at, T value) {
    if (at + sizeof value > file.size()) throw std::runtime_error("broken " + path);
    std::memcpy(&value, &file[at], sizeof value);
    return value;
  };
  int next = -1;
  // a 100 byte header, then records: number and length in big endian, type, box, ring and point counts, ring starts, points
  for (size_t at = 100, end; at < file.size(); at = end) {
    const size_t body = at + 8, rings = number(body + 36, 0), points = number(body + 40, 0), starts = body + 44;
    end = body + std::byteswap(number(at + 4, 0u)) * 2;
    Shape& shape = shapes.emplace_back(next--, std::vector<std::vector<Spot>>{});
    for (size_t r = 0; r < rings; ++r) {
      const size_t from = number(starts + r * 4, 0), to = r + 1 < rings ? number(starts + r * 4 + 4, 0) : points;
      auto& ring = shape.rings.emplace_back();
      for (size_t i = from; i < to; ++i) {
        const size_t point = starts + rings * 4 + i * 16;
        ring.push_back(project(number(point + 8, 0.0), number(point, 0.0)));
      }
    }
  }
}

// height in metres is packed into the colour channels
std::vector<float> loadHeights() {
  std::vector<float> heights(kHeightW * kHeightH);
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
        heights[(ty * kTile + i / kTile) * kHeightW + tx * kTile + i % kTile] = rgb[i * 3] * 256 + rgb[i * 3 + 1] + rgb[i * 3 + 2] / 256.0f - 32768;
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
      for (int x = std::max(0, int(std::ceil(hits[y][i] - 0.5))); x < std::min(layer.w, int(std::ceil(hits[y][i + 1] - 0.5))); ++x) grid[y * layer.w + x] = shape.area;
  }
}

// draws the lakes that have open water inside their shore, at far zooms the others would only be specks
void fillLakes(std::vector<int>& grid, const Layer& layer, const std::vector<Shape>& shapes) {
  constexpr int enough = 3;
  std::vector<int> water(grid.size());
  for (const Shape& s : shapes) if (s.area < 0) fill(water, layer, s);
  std::map<int, int> open;
  for (int y = 1; y < layer.h - 1; ++y)
    for (int x = 1; x < layer.w - 1; ++x)
      if (const int* p = &water[y * layer.w + x]; *p && p[-1] && p[1] && p[-layer.w] && p[layer.w]) ++open[*p];
  for (size_t i = 0; i < grid.size(); ++i) if (water[i] && open[water[i]] >= enough) grid[i] = water[i];
}

// one byte per pixel, land: 0 = water, else (prefecture - 1) * 5 + shade + 1, towns: number inside the prefecture
struct Baked { string land, towns; };

Baked bake(const Layer& layer, double steep, const std::vector<Shape>& shapes, const std::vector<float>& heights) {
  const auto [zoom, w, h] = layer;
  std::vector<int> grid(w * h);
  for (const Shape& s : shapes) if (s.area > 0) fill(grid, layer, s);
  fillLakes(grid, layer, shapes);

  // average height under each pixel
  const double world = 256 * std::exp2(std::end(kLayers)[-1].zoom), size = std::exp2(std::end(kLayers)[-1].zoom - zoom);
  const Spot corner{(122.8 + 180) / 360 * world - kTileX * kTile, (0.5 - std::asinh(std::tan(45.8 * std::numbers::pi / 180)) / (2 * std::numbers::pi)) * world - kTileY * kTile};
  std::vector<float> z(w * h);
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
  std::vector<float> smooth(w * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      for (int i = 0; i < 9; ++i) smooth[index(x, y)] += std::max(0.0f, z[index(x + i % 3 - 1, y + i / 3 - 1)]) / 9;
  Baked out{string(w * h, 0), string(w * h, 0)};
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int area = grid[index(x, y)];
      if (area <= 0) continue;
      const double slope = (smooth[index(x + 1, y)] - smooth[index(x - 1, y)] + smooth[index(x, y + 1)] - smooth[index(x, y - 1)]) / 2;
      const double light = 0.22 + std::clamp(0.5 + slope / steep, 0.0, 1.0) * 0.5 + std::min(smooth[index(x, y)] / 2600, 1.0f) * 0.28;
      out.towns[index(x, y)] = char(area % 256);
      out.land[index(x, y)] = char((area / 256 - 1) * 5 + std::clamp(int(light * 5), 0, 4) + 1);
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

// number of the town at a spot inside its prefecture, or the nearest one
int townAt(const Baked& closest, int prefecture, double lat, double lon) {
  const auto [zoom, w, h] = std::end(kLayers)[-1];
  const Spot s = project(lat, lon);
  const int px = int(s.x * std::exp2(zoom)), py = int(s.y * std::exp2(zoom));
  for (int r = 0; r < 64; ++r)
    for (int y = std::max(0, py - r); y <= std::min(h - 1, py + r); ++y)
      for (int x = std::max(0, px - r); x <= std::min(w - 1, px + r); ++x)
        if ((uint8_t(closest.land[y * w + x]) + 4) / 5 == prefecture) return uint8_t(closest.towns[y * w + x]);
  throw std::runtime_error("no land near a town");
}

// moves a spot that lands across a border or in the sea to the nearest one inside its town
void moveInside(const Baked& closest, int prefecture, int area, double& lat, double& lon) {
  const auto [zoom, w, h] = std::end(kLayers)[-1];
  const double size = std::exp2(zoom);
  const Spot s = project(lat, lon);
  const int px = int(s.x * size), py = int(s.y * size);
  const auto own = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && (uint8_t(closest.land[y * w + x]) + 4) / 5 == prefecture && uint8_t(closest.towns[y * w + x]) == area; };
  if (own(px, py)) return;
  // clear of the border when there is room
  for (const int margin : {1, 0})
    for (int r = 1; r < 8 + 64 * !margin; ++r)
      for (int y = py - r; y <= py + r; ++y)
        for (int x = px - r; x <= px + r; ++x)
          if (own(x, y) && own(x - margin, y) && own(x + margin, y) && own(x, y - margin) && own(x, y + margin)) {
            lat = latitude((y + 0.5) / size), lon = longitude((x + 0.5) / size);
            return;
          }
  throw std::runtime_error("a town is far from its area");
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

// official names of the towns in a prefecture, in the order of their numbers
using Names = std::vector<string>;

// prefecture names in order, then towns with the largest first
string loadTowns(const string& near, const Baked& closest, const std::vector<Names>& official) {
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
  const auto add = [&](const Row& at, int people, bool isCapital, const string& kind, const string& name, int area = 0) {
    if (!spot(at)) { std::cerr << "skipped, not on the map: " << name << '\n'; return; }
    const int prefecture = prefectures.at(at[10]);
    double lat = std::stod(at[4]), lon = std::stod(at[5]);
    // tokyo has no town of its own, only wards
    if (!area && !(kind == "-" && isCapital)) area = townAt(closest, prefecture, lat, lon);
    if (area) moveInside(closest, prefecture, area, lat, lon);
    towns.push_back({people, prefecture, area, isCapital, lat, lon, kind, name});
  };
  // the official name is more exact than the location, some towns are placed just across their border
  const auto areaOf = [&](const Row& c, const Row& aliases) {
    const Names& names = official[prefectures.at(c[10]) - 1];
    const auto known = [&](const string& name) { return std::ranges::contains(aliases, name); };
    const auto found = std::ranges::find_if(names, known);
    return found != names.end() && std::ranges::count_if(names, known) == 1 ? int(found - names.begin()) + 1 : 0;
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
    add(center ? *center : c, people, isCapital, kind, name, areaOf(c, aliases));
  }

  // other settlements with a known population
  for (const Row& c : settlements)
    if (const int people = std::stoi(c[14]); !merged.contains(&c) && (people || c[7].starts_with("PPLA"))) add(c, people, capital(c), "-", shortName(c[2], c[3]));
  std::ranges::stable_sort(towns, std::greater{}, &Town::people);

  string out;
  for (const string& n : names) out += n + '\n';
  for (const Town& t : towns) out += std::format("{} {} {} {} {:.4f} {:.4f} {} {}\n", t.people, t.prefecture, t.area, int(t.capital), t.lat, t.lon, t.kind, t.name);
  std::cout << std::format("{} towns, {} capitals\n", towns.size(), std::ranges::count_if(towns, &Town::capital));
  return out;
}

int main() try {
  std::vector<Shape> shapes;
  std::vector<Names> official(47);
  for (int i = 1; i <= 47; ++i) {
    std::map<string, int> towns;
    const auto areaOf = [&](string_view feature) {
      const auto field = [&](string_view name) {
        const size_t at = feature.find(name);
        if (at == string_view::npos) return string_view();
        const string_view value = feature.substr(at + name.size());
        return value.substr(0, value.find('"'));
      };
      // land without a town has no code, the wards of a city count as one town
      const string_view code = field("\"N03_007\":\""), city = field("\"N03_003\":\"");
      if (code.empty()) return 0;
      const bool ward = city.ends_with("市");
      const auto [town, added] = towns.try_emplace(string(ward ? city : code), int(towns.size()) + 1);
      if (added) official[i - 1].emplace_back(ward ? city : field("\"N03_004\":\""));
      return i * 256 + town->second;
    };
    loadShapes(std::format("raw/{:02}.json", i), areaOf, shapes);
  }
  loadLakes("raw/W09-05-g_Lake.shp", shapes);

  const std::vector<float> heights = loadHeights();
  // lower numbers give stronger shadows
  constexpr double steep[] = {900, 840, 790, 480, 300};
  std::vector<string> layers;
  Baked closest;
  for (size_t i = 0; i < std::size(kLayers); ++i) {
    closest = bake(kLayers[i], steep[i], shapes, heights);
    layers.push_back(closest.land);
  }
  const string towns = loadTowns(layers[2], closest, official);

  string body;
  std::vector<uint32_t> index{uint32_t(towns.size())};
  const auto add = [&](const string& part) {
    index.push_back(uint32_t(body.size()));
    uLongf size = compressBound(part.size());
    string packed(size, 0);
    compress2(reinterpret_cast<Bytef*>(packed.data()), &size, reinterpret_cast<const Bytef*>(part.data()), part.size(), 9);
    body.append(packed, 0, size);
  };
  const auto addLayer = [&](const Layer& layer, const string& pixels) {
    const auto [zoom, w, h] = layer;
    for (int top = 0; top < h; top += kSquare)
      for (int left = 0; left < w; left += kSquare) {
        string square(kSquare * kSquare, 0);
        for (int y = top; y < std::min(h, top + kSquare); ++y) std::copy_n(&pixels[y * w + left], std::min(kSquare, w - left), &square[(y - top) * kSquare]);
        // squares with only sea take no space
        if (square.find_first_not_of('\0') == string::npos) index.push_back(uint32_t(body.size()));
        else add(square);
      }
  };
  for (size_t i = 0; i < std::size(kLayers); ++i) addLayer(kLayers[i], layers[i]);
  // town borders only show at the closest zoom
  addLayer(std::end(kLayers)[-1], closest.towns);
  add(towns);
  index.push_back(uint32_t(body.size()));

  std::ofstream out("map.bin", std::ios::binary);
  out.write(reinterpret_cast<const char*>(index.data()), std::streamsize(index.size() * 4)).write(body.data(), std::streamsize(body.size()));
  if (!out.flush()) throw std::runtime_error("cannot write map.bin");
  std::cout << (index.size() * 4 + body.size()) / 1024 << " KB\n";
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
