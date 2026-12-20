// the map itself: data, names and drawing, shared by the command line and browser versions
#pragma once
#include <zlib.h>

#include <algorithm>
#include <bitset>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "map.hpp"

using Bytes = std::vector<uint8_t>;
using std::string, std::string_view;

constexpr int kMapW = 286, kMapH = 322, kPanelW = 84, kW = kMapW + kPanelW;

constexpr uint8_t kPacked[] = {
#embed "map.bin"
};

// shades run from dark to bright
enum Color : uint8_t { Sea, Grid, Coast, Ink, Dim, Lit = Dim + 5, Been = Lit + 5, BeenEdge = Been + 5, DimEdge, LitEdge, DimTown, LitTown, Pin, Glow, White, Text, Muted, Green, Panel, Off, Button, Pressed, Bevel, Shadow, Colors };
constexpr uint32_t kPalette[Colors] = {
    0x07110d, 0x12301f, 0x2a6b48, 0x06100a,
    0x161d1a, 0x1e2723, 0x27322d, 0x313e38, 0x3f4e46,
    0x0f4a26, 0x187036, 0x24994a, 0x3cc96a, 0x86f0a8,
    0x053a1e, 0x08502a, 0x0b6b38, 0x128f4b, 0x3fd083, 0x39ff88,
    0x0a120e, 0x062312, 0x1b2420, 0x1a7036, 0xfbbf24, 0xfff3c4, 0xe6ffee, 0xbdeccd, 0x5f9a78, 0x4ade80,
    0x0c1f15, 0x1c3a29, 0x12402a, 0x1f7f41, 0x3cc96a, 0x08210f};

// five rows per letter, rows separated by /
constexpr string_view kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/-+";
constexpr string_view kFont[] = {
    "###/#.#/###/#.#/#.#", "##./#.#/##./#.#/##.", "###/#../#../#../###", "##./#.#/#.#/#.#/##.", "###/#../##./#../###",
    "###/#../##./#../#..", "####/#.../#.##/#..#/####", "#.#/#.#/###/#.#/#.#", "#/#/#/#/#", "..#/..#/..#/#.#/###",
    "#..#/#.#./##../#.#./#..#", "#../#../#../#../###", "#...#/##.##/#.#.#/#...#/#...#", "#..#/##.#/#.##/#..#/#..#",
    "####/#..#/#..#/#..#/####", "###/#.#/###/#../#..", "####/#..#/#..#/#.##/####", "###/#.#/##./#.#/#.#", "###/#../###/..#/###",
    "###/.#./.#./.#./.#.", "#..#/#..#/#..#/#..#/####", "#.#/#.#/#.#/#.#/.#.", "#...#/#...#/#.#.#/##.##/#...#", "#.#/#.#/.#./#.#/#.#",
    "#.#/#.#/###/.#./.#.", "###/..#/.#./#../###", "###/#.#/#.#/#.#/###", "##/.#/.#/.#/.#", "###/..#/###/#../###",
    "###/..#/###/..#/###", "#.#/#.#/###/..#/..#", "###/#../###/..#/###", "###/#../###/#.#/###", "###/..#/..#/..#/..#",
    "###/#.#/###/#.#/###", "###/#.#/###/..#/###", "..#/..#/.#./#../#..", ".../.../###/.../...", ".../.#./###/.#./..."};

constexpr int kLevels = std::size(kLayers);

struct Point { int x, y; };
struct Box {
  int x0, y0, x1, y1;
  bool contains(Point p) const { return p.x >= x0 && p.y >= y0 && p.x < x1 && p.y < y1; }
  bool overlaps(const Box& b) const { return x0 < b.x1 && b.x0 < x1 && y0 < b.y1 && b.y0 < y1; }
};

struct Town {
  int people, prefecture, area;
  bool capital;
  double lat, lon;
  string kind, name;
  // only tokyo is a city without a town of its own, it consists of wards
  bool tokyo() const { return !area; }
  bool ward() const { return kind == "ku"; }
};

// unpacks the squares of map.bin when they are needed, and forgets them when there are many
class Squares {
  static constexpr int kMost = 64;
  std::vector<uint32_t> index;
  std::vector<const uint8_t*> ready;
  std::vector<Bytes> open;
  Bytes sea = Bytes(kSquare * kSquare);

  Bytes unpack(int part, size_t size) const {
    Bytes out(size);
    uLongf length = size;
    if (uncompress(out.data(), &length, kPacked + index.size() * 4 + index[part + 1], index[part + 2] - index[part + 1]) != Z_OK) throw std::runtime_error("broken map data");
    return out;
  }

  void forget() {
    open.clear();
    for (size_t i = 0; i < ready.size(); ++i) ready[i] = index[i + 1] == index[i + 2] ? sea.data() : nullptr;
  }

public:
  Squares() {
    int count = 0;
    for (const Layer& l : kLayers) count += squares(l.w) * squares(l.h);
    // the closest layer comes twice, the second one has the towns
    count += squares(kLayers[kLevels - 1].w) * squares(kLayers[kLevels - 1].h);
    ready.resize(count), index.resize(count + 3);
    std::memcpy(index.data(), kPacked, index.size() * 4);
    forget();
  }

  const uint8_t* get(int i) {
    if (!ready[i]) {
      if (open.size() == kMost) forget();
      open.push_back(unpack(i, kSquare * kSquare));
      ready[i] = open.back().data();
    }
    return ready[i];
  }

  Bytes towns() const { return unpack(int(ready.size()), index[0]); }
};

// the whole country at one zoom level: 0 = water, else (prefecture - 1) * 5 + shade + 1
struct Map : Layer {
  Squares* squares;
  int first, columns;

  int at(int x, int y, int skip = 0) const { return x >= 0 && y >= 0 && x < w && y < h ? squares->get(first + skip + y / kSquare * columns + x / kSquare)[y % kSquare * kSquare + x % kSquare] : 0; }
  // number of the town inside its prefecture, only the closest layer has them
  int town(int x, int y) const { return at(x, y, columns * ::squares(h)); }
  int prefecture(int x, int y) const { return (at(x, y) + 4) / 5; }
  bool coast(int x, int y) const { return at(x - 1, y) || at(x + 1, y) || at(x, y - 1) || at(x, y + 1); }
  Point find(double lat, double lon) const {
    const Spot s = project(lat, lon);
    return {int(s.x * std::exp2(zoom)), int(s.y * std::exp2(zoom))};
  }
};

// the view never leaves one of these: north-west corner, size and place on the whole map
struct Area { double lat, lon; int w, h; Point at; };
constexpr Area kAreas[] = {
    {45.8, 128.3, kMapW, kMapH, {0, 0}},
    {30.12, 122.8, 140, 114, {4, 4}},    // okinawa, amami and daito
    {27.8, 140.4, 52, 58, {230, 260}}};  // ogasawara

// a town opens at the close-up
constexpr int kTownLevel = 2;

struct Atlas {
  std::unique_ptr<Squares> data = std::make_unique<Squares>();
  std::vector<Map> maps;
  std::vector<string> prefectures;
  std::vector<Town> towns;
  std::vector<Spot> land;  // every town and every bit of land on the second layer

  Atlas() {
    int first = 0;
    for (const Layer& l : kLayers) maps.push_back({l, data.get(), first, squares(l.w)}), first += squares(l.w) * squares(l.h);

    const Bytes list = data->towns();
    const char* line = reinterpret_cast<const char*>(list.data());
    const char* const last = line + list.size();
    for (const char* end; (end = std::find(line, last, '\n')) != last; line = end + 1) {
      if (prefectures.size() < 47) { prefectures.emplace_back(line, end); continue; }
      Town t;
      int capital, name;
      char kind[8];
      std::sscanf(line, "%d %d %d %d %lf %lf %7s %n", &t.people, &t.prefecture, &t.area, &capital, &t.lat, &t.lon, kind, &name);
      t.capital = capital, t.kind = kind, t.name.assign(line + name, end);
      land.push_back(project(t.lat, t.lon));
      towns.push_back(std::move(t));
    }

    const Map& m = maps[1];
    const double size = std::exp2(m.zoom);
    for (int y = 0; y < m.h; ++y)
      for (int x = 0; x < m.w; ++x) if (m.at(x, y)) land.push_back({(x + 0.5) / size, (y + 0.5) / size});
  }
};

// lowercase letters only, so case, spaces and hyphens don't matter
string letters(string_view s) {
  string out;
  for (const char c : s) if (std::isalpha(uint8_t(c))) out += char(std::tolower(uint8_t(c)));
  return out;
}

// finds "fuchu", "fuchu, hiroshima" or "fuchu-shi, hiroshima"
const Town& lookup(const Atlas& atlas, const string& text) {
  const size_t comma = std::min(text.find(','), text.size());
  const string name = letters(text.substr(0, comma)), area = letters(text.substr(comma));
  const auto prefecture = [&](const Town& t) { return atlas.prefectures[t.prefecture - 1]; };
  const auto full = [&](const Town& t) { return t.name + (t.kind == "-" ? "" : "-" + t.kind) + ", " + prefecture(t); };

  const Town* best = nullptr;
  string others;
  for (const Town& t : atlas.towns) {
    if ((name != letters(t.name) && name != letters(t.name + t.kind)) || (!area.empty() && area != letters(prefecture(t)))) continue;
    // a town of its own comes before a larger district with the same name
    if (!best || (best->kind == "-" && t.kind != "-")) best = &t;
    else if (t.kind != "-") others += (others.empty() ? "" : "; ") + full(t);
  }
  if (!best) throw std::runtime_error("unknown town: " + text);
  if (!others.empty()) std::fputs((text + ": using " + full(*best) + ", not " + others + "\n").c_str(), stderr);
  return *best;
}

// one town per line, # starts a comment
std::vector<Town> readPlaces(string_view text, const Atlas& atlas) {
  std::vector<Town> places;
  while (!text.empty()) {
    string line(text.substr(0, text.find('\n')));
    text.remove_prefix(std::min(line.size() + 1, text.size()));
    line.resize(std::min(line.size(), line.find('#')));
    line.erase(line.find_last_not_of(" \t\r") + 1);
    line.erase(0, line.find_first_not_of(" \t"));
    if (!line.empty()) places.push_back(lookup(atlas, line));
  }
  return places;
}

struct Canvas {
  int w = kW, h = kMapH;
  Bytes px = Bytes(w * h);

  void rect(int x, int y, int wide, int high, Color c) {
    for (int j = std::max(y, 0); j < std::min(y + high, h); ++j)
      for (int i = std::max(x, 0); i < std::min(x + wide, w); ++i) px[j * w + i] = c;
  }
  void fill(const Box& b, Color c) { rect(b.x0, b.y0, b.x1 - b.x0, b.y1 - b.y0, c); }

  void frame(const Box& b, Color light, Color dark) {
    fill({b.x0, b.y0, b.x1, b.y0 + 1}, light), fill({b.x0, b.y0, b.x0 + 1, b.y1}, light);
    fill({b.x0, b.y1 - 1, b.x1, b.y1}, dark), fill({b.x1 - 1, b.y0, b.x1, b.y1}, dark);
  }

  static int width(string_view s);

  // returns the width, scale 0 only measures
  int text(int x, int y, string_view s, Color c, int scale = 1) {
    const int start = x, step = std::max(scale, 1);
    for (char ch : s) {
      const size_t letter = kLetters.find(char(std::toupper(uint8_t(ch))));
      if (letter == string_view::npos) { x += 3 * step; continue; }
      const string_view glyph = kFont[letter];
      const int width = int(glyph.find('/'));
      for (int i = 0; i < int(glyph.size()); ++i)
        if (glyph[i] == '#') rect(x + i % (width + 1) * step, y + i / (width + 1) * step, scale, scale, c);
      x += (width + 1) * step;
    }
    return x - start - step;
  }
};

int Canvas::width(string_view s) { return Canvas{0, 0}.text(0, 0, s, Ink, 0); }

struct Dot { Point at; int size; const Town* town; };
struct Label { Point at; string_view name; Color color; };
struct Mark { Point at; bool small; int place; };
struct Scene { std::vector<Dot> dots; std::vector<Label> labels; std::vector<Mark> pins; };

// what is on screen, from is the map position of the top left corner
struct View { int level = 0, area = 0; Point from{}; };

// what the user is doing: on is what the pointer is on, 0-2 = buttons, 3 and up = visited towns, dot is for towns not visited, prefecture is for the squares,
// wards is whether the wards of tokyo are listed, tall is the layout for phones
struct Focus { int on = -1; const Town* dot = nullptr; int prefecture = 0; bool held = false; int chosen = -1, top = 0; bool wards = false, tall = false; };

constexpr int kPanelX = kMapW + 8;
constexpr int kListY = 158, kListStep = 10, kRows = 15, kScrollX = kW - 5;
// on phones the panel is below the map, twice as large and with the whole list
constexpr int kTallX = 8, kTallSquares = kMapH + 64, kTallList = kTallSquares + 72, kTallStep = 20;

Box buttonBox(int i, bool tall) {
  const int x = tall ? 6 + i * 93 : kMapW + 6, y = tall ? kMapH + 8 : 34 + i * 16;
  return {x, y, x + (tall ? 88 : kPanelW - 12), y + (tall ? 28 : 13)};
}

Box squareBox(int i, bool tall) {
  const int wide = tall ? 16 : 12, step = tall ? 17 : 5;
  const int x = (tall ? kTallX : kPanelX) + i % wide * step, y = (tall ? kTallSquares : 119) + i / wide * step;
  return {x, y, x + step - 1 - tall, y + step - 1 - tall};
}

// the tall list has two columns, the first one is filled first
Box rowBox(int i, int count, bool tall) {
  if (!tall) return {kPanelX, kListY + i * kListStep - 2, kW - 6, kListY + (i + 1) * kListStep - 2};
  const int half = (count + 1) / 2, x = kTallX + i / half * (kMapW / 2 - 4), y = kTallList + i % half * kTallStep;
  return {x, y, x + kMapW / 2 - 10, y + kTallStep};
}

int tallHeight(int count) { return kTallList + (count + 1) / 2 * kTallStep + 6; }

struct Chizu {
  Atlas atlas;
  std::vector<Town> places;  // a to z, wards right after tokyo
  std::vector<string> tags;  // only for places that share a name
  std::bitset<48> open;
  std::vector<int> prefectures;  // unlocked ones first, both groups a to z
  std::bitset<48 * 256> been;  // prefecture * 256 + town
  Town newest{};

  explicit Chizu(string_view text) : places(readPlaces(text, atlas)) {
    // new places go at the end of the file
    if (!places.empty()) newest = places.back();
    for (const Town& t : places) open.set(t.prefecture), been.set(t.prefecture * 256 + t.area, !t.tokyo());
    for (int i = 1; i <= 47; ++i) prefectures.push_back(i);
    std::ranges::sort(prefectures, {}, [&](int i) { return std::pair(!open[i], letters(atlas.prefectures[i - 1])); });
    const bool grouped = std::ranges::any_of(places, &Town::tokyo);
    const auto key = [&](const Town& t) {
      const bool inside = grouped && t.ward();
      return std::tuple(inside ? "tokyo" : letters(t.name), inside, letters(t.name), -t.people, t.lat, t.lon);
    };
    std::ranges::sort(places, {}, key);
    const auto repeats = std::ranges::unique(places, {}, key);
    places.erase(repeats.begin(), repeats.end());
    for (const Town& t : places) {
      const auto shared = [&](const Town& o) { return &o != &t && o.name == t.name; };
      const auto sameArea = [&](const Town& o) { return shared(o) && o.prefecture == t.prefecture; };
      const string& prefecture = atlas.prefectures[t.prefecture - 1];
      tags.push_back(std::ranges::any_of(places, sameArea) && t.kind != "-" ? t.kind + " " + prefecture : std::ranges::any_of(places, shared) ? prefecture : "");
    }
  }

  // the places in the list, the wards are hidden until tokyo is opened
  std::vector<int> rows(bool wards) const {
    const bool all = wards || std::ranges::none_of(places, &Town::tokyo);
    std::vector<int> out;
    for (int i = 0; i < int(places.size()); ++i) if (all || !places[i].ward()) out.push_back(i);
    return out;
  }

  bool opens(int place) const { return places[place].tokyo() && std::ranges::any_of(places, &Town::ward); }

  // an area in pixels of a zoom level
  Box bounds(int area, int level) const {
    const Area& a = kAreas[area];
    const double size = std::exp2(kLayers[level].zoom - kLayers[0].zoom);
    const Point p = atlas.maps[level].find(a.lat, a.lon);
    return {p.x, p.y, p.x + int(a.w * size), p.y + int(a.h * size)};
  }

  int areaOf(const Town& t) const {
    const Point p = atlas.maps[0].find(t.lat, t.lon);
    for (int i = 1; i < int(std::size(kAreas)); ++i) if (bounds(i, 0).contains(p)) return i;
    return 0;
  }

  // map position of a town, the whole map shows every area at its own place
  Point spot(const Town& t, int level) const {
    const Point p = atlas.maps[level].find(t.lat, t.lon);
    if (level) return p;
    const int area = areaOf(t);
    const Box b = bounds(area, 0);
    return {p.x - b.x0 + kAreas[area].at.x, p.y - b.y0 + kAreas[area].at.y};
  }

  // keeps the view inside its area and near land, a smaller area is centred
  View clamped(View v) const {
    if (!v.level) return {};
    const Box b = bounds(v.area, v.level);
    // shortest move that brings land well into view
    constexpr int margin = 80;
    const double size = std::exp2(kLayers[v.level].zoom);
    Point best{};
    long shortest = -1;
    for (const Spot& s : atlas.land) {
      const Point p{int(s.x * size), int(s.y * size)};
      if (!b.contains(p)) continue;
      const long x = p.x - std::clamp(p.x, v.from.x + margin, v.from.x + kMapW - margin), y = p.y - std::clamp(p.y, v.from.y + margin, v.from.y + kMapH - margin);
      if (const long length = x * x + y * y; shortest < 0 || length < shortest) best = {int(x), int(y)}, shortest = length;
      if (!shortest) break;
    }
    v.from = {v.from.x + best.x, v.from.y + best.y};
    const auto fit = [](int at, int from, int to, int size) { return to - from < size ? (from + to - size) / 2 : std::clamp(at, from, to - size); };
    v.from = {fit(v.from.x, b.x0, b.x1, kMapW), fit(v.from.y, b.y0, b.y1, kMapH)};
    return v;
  }

  View viewOf(const Town& t, int level) const {
    const Point p = atlas.maps[level].find(t.lat, t.lon);
    return clamped({level, areaOf(t), {p.x - kMapW / 2, p.y - kMapH / 2}});
  }

  Scene layout(int area, int level, int chosen = -1) const;
  int squareAt(Point p, bool tall) const;
  void drawMap(Canvas& c, int level, Point from, Box to, int marked = 0) const;
  void drawHint(Canvas& c, const View& v, const Town& t, int place = -1) const;
  void drawPanel(Canvas& c, const View& v, const Focus& focus) const;
  void draw(Canvas& c, const View& v, const Scene& scene, const Focus& focus) const;
};

// pins and names for visited towns, names for prefecture capitals, dots for other large towns, or for all of them at the closest zoom
// covers a whole area, so nothing jumps around when the view moves
Scene Chizu::layout(int area, int level, int chosen) const {
  Scene scene;
  const Map& m = atlas.maps[level];
  const auto near = [](Point a, Point b, int gap) { return std::max(std::abs(a.x - b.x), std::abs(a.y - b.y)) < gap; };

  // when pins would cover each other the chosen town keeps its pin, then the largest
  std::vector<int> order;
  for (int i = 0; i < int(places.size()); ++i) if (!level || areaOf(places[i]) == area) order.push_back(i);
  std::ranges::sort(order, {}, [&](int i) { return std::pair(i != chosen, -places[i].people); });
  for (const int i : order)
    if (const Point p = spot(places[i], level); std::ranges::none_of(scene.pins, [&](const Mark& q) { return near(p, q.at, 4); })) scene.pins.push_back({p, !level, i});
  if (!level) return scene;
  for (Mark& a : scene.pins) a.small = std::ranges::count_if(scene.pins, [&](const Mark& b) { return near(a.at, b.at, 6); }) > 1;

  const Box limits = bounds(area, level), inner{limits.x0 + 3, limits.y0 + 3, limits.x1 - 3, limits.y1 - 3};
  std::vector<Box> used;
  std::vector<Point> spots;
  const auto find = [&](const Town& t) { return m.find(t.lat, t.lon); };
  const auto crowded = [&](Point p, int gap) { return std::ranges::any_of(spots, [&](Point q) { return (p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) < gap * gap; }); };
  const bool all = level == kLevels - 1;
  std::vector<Point> towns;
  if (all) for (const Town& t : atlas.towns) if (t.kind != "-") towns.push_back(find(t));
  const auto add = [&](Point p) { spots.push_back(p), used.push_back({p.x - 4, p.y - 4, p.x + 5, p.y + 5}); };
  const auto covers = [](const Box& b, Point p) { return p.x >= b.x0 - 2 && p.x <= b.x1 && p.y >= b.y0 - 2 && p.y <= b.y1; };
  const auto label = [&](Point p, string_view name, Color color, bool force = false) {
    const int w = Canvas::width(name);
    // right of the dot, then left, above, below and the corners when there is no room
    // where every town has a dot, the place that hides the fewest
    Point best{};
    Box taken{};
    long fewest = -1;
    const int right = p.x + 7, left = p.x - 6 - w, middle = p.x - w / 2;
    for (const auto [x, y] : {Point{right, p.y - 2}, {left, p.y - 2}, {middle, p.y - 11}, {middle, p.y + 7}, {right, p.y - 8}, {right, p.y + 4}, {left, p.y - 8}, {left, p.y + 4}}) {
      const Box b{x - 2, y - 2, x + w + 2, y + 7};
      if (b.x0 < limits.x0 || b.y0 < limits.y0 || b.x1 > limits.x1 || b.y1 > limits.y1 || (!force && std::ranges::any_of(used, [&](const Box& u) { return b.overlaps(u); }))) continue;
      const long hidden = std::ranges::count_if(towns, [&](Point q) { return covers(b, q); });
      if (fewest < 0 || hidden < fewest) best = {x, y}, taken = b, fewest = hidden;
      if (!fewest) break;
    }
    if (fewest < 0) return false;
    used.push_back(taken);
    scene.labels.push_back({best, name, color});
    return true;
  };

  for (const Mark& pin : scene.pins) add(pin.at);
  std::vector<const Town*> capitals;
  for (const Town& t : atlas.towns)
    if (const Point p = find(t); t.capital && inner.contains(p) && !crowded(p, 6)) add(p), scene.dots.push_back({p, 3, &t}), capitals.push_back(&t);
  // the chosen town always gets its name, whatever is under it goes away
  if (!scene.pins.empty() && scene.pins[0].place == chosen && !label(scene.pins[0].at, places[chosen].name, White) && label(scene.pins[0].at, places[chosen].name, White, true)) {
    const Box name = used.back();
    const auto covered = [&](Point p) { return name.overlaps({p.x - 3, p.y - 3, p.x + 4, p.y + 4}); };
    std::erase_if(scene.pins, [&](const Mark& pin) { return pin.place != chosen && covered(pin.at); });
    std::erase_if(scene.dots, [&](const Dot& d) { return covered(d.at); });
    std::erase_if(capitals, [&](const Town* t) { return covered(find(*t)); });
  }
  for (const Mark& pin : scene.pins) if (pin.place != chosen) label(pin.at, places[pin.place].name, Pin);
  for (const Town* t : capitals) label(find(*t), t->name, White);

  // largest first, well apart and never under a name
  for (const Town& t : atlas.towns) {
    const bool large = t.people > 50000;
    if (!large && !all) break;
    // districts are sometimes in the wrong place
    if (t.kind == "-") continue;
    const Point p = find(t);
    if (inner.contains(p) && !crowded(p, all ? 2 : 24) && std::ranges::none_of(used, [&](const Box& b) { return covers(b, p); })) spots.push_back(p), scene.dots.push_back({p, large ? 2 : 1, &t});
  }
  return scene;
}

// copies part of a zoom level to a box on the canvas, the marked prefecture stands out
void Chizu::drawMap(Canvas& c, int level, Point from, Box to, int marked) const {
  const Map& m = atlas.maps[level];
  const int w = to.x1 - to.x0, h = to.y1 - to.y0;
  const auto line = [&](int x, int y) {
    // water next to land stays clear
    if (!m.at(x, y) && !m.coast(x, y)) c.rect(to.x0 + x - from.x, to.y0 + y - from.y, 1, 1, Grid);
  };
  for (int y = from.y; y < from.y + h; ++y)
    for (int x = from.x; x < from.x + w; ++x) {
      const int p = m.prefecture(x, y), right = m.prefecture(x + 1, y), below = m.prefecture(x, y + 1);
      const bool lit = open[p], edge = (right && right != p) || (below && below != p);
      const int town = p && level == kLevels - 1 ? m.town(x, y) : 0;
      const bool border = town && ((right && m.town(x + 1, y) != town) || (below && m.town(x, y + 1) != town));
      const auto visited = [&](int i, int j) { return been[m.prefecture(i, j) * 256 + m.town(i, j)]; };
      const bool here = town && visited(x, y), rim = here && !(visited(x - 1, y) && visited(x + 1, y) && visited(x, y - 1) && visited(x, y + 1));
      const auto other = [&](int i, int j) { return m.prefecture(i, j) != p; };
      if (p && p == marked) {
        const bool outline = other(x - 1, y) || other(x + 1, y) || other(x, y - 1) || other(x, y + 1);
        c.rect(to.x0 + x - from.x, to.y0 + y - from.y, 1, 1, outline ? White : Color((lit ? Lit : Dim) + std::min((m.at(x, y) - 1) % 5 + 1, 4)));
        continue;
      }
      const int color = !p ? (m.coast(x, y) ? Coast : Sea) : rim ? BeenEdge : edge ? (lit ? LitEdge : DimEdge) : border ? (lit ? LitTown : DimTown) : (here ? Been : lit ? Lit : Dim) + (m.at(x, y) - 1) % 5;
      c.rect(to.x0 + x - from.x, to.y0 + y - from.y, 1, 1, Color(color));
    }
  for (double d = 20; d < 150; d += 2.0 / (1 << level)) {
    const Point p = m.find(std::min(d, 80.0), d);
    if (p.x >= from.x && p.x < from.x + w) for (int y = from.y; y < from.y + h; ++y) line(p.x, y);
    if (p.y >= from.y && p.y < from.y + h) for (int x = from.x; x < from.x + w; ++x) line(x, p.y);
  }
}

// dark rims go first, so they never cover a neighbour
void drawPins(Canvas& c, const std::vector<Mark>& pins, Point from, int chosen) {
  const auto square = [&](const Mark& pin, int r, Color color) { c.rect(pin.at.x - from.x - r, pin.at.y - from.y - r, 2 * r + 1, 2 * r + 1, color); };
  for (const Mark& pin : pins) square(pin, pin.small ? 2 : 3, Ink);
  for (const Mark& pin : pins) {
    square(pin, pin.small ? 1 : 2, pin.place == chosen ? White : Pin);
    if (!pin.small) square(pin, 1, Ink);
    square(pin, 0, Glow);
  }
}

// prefecture of the square under the pointer, 0 = none
int Chizu::squareAt(Point p, bool tall) const {
  // the gap after a square belongs to it
  for (int i = 0; i < 47; ++i) if (const Box b = squareBox(i, tall); Box{b.x0, b.y0, b.x1 + 1 + tall, b.y1 + 1 + tall}.contains(p)) return prefectures[i];
  return 0;
}

// what a click on the panel would hit, see Focus
int panelAt(Point p, const std::vector<int>& rows, const Focus& focus) {
  for (int i = 0; i < 3; ++i) if (buttonBox(i, focus.tall).contains(p)) return i;
  const int count = int(rows.size()), shown = focus.tall ? count : std::min(count - focus.top, kRows);
  for (int i = 0; i < shown; ++i) if (rowBox(i, count, focus.tall).contains(p)) return 3 + rows[focus.top + i];
  return -1;
}

// zoom buttons rest at the first and last level
bool usable(int button, int level) { return button == 1 ? level < kLevels - 1 : button == 2 ? level > 0 : true; }

void Chizu::drawPanel(Canvas& c, const View& v, const Focus& focus) const {
  const bool tall = focus.tall;
  const int scale = tall ? 2 : 1;
  const std::vector<int> rows = this->rows(focus.wards);
  const int count = int(rows.size()), opened = int(open.count());
  const auto centred = [&](const Box& b, string_view s, Color color, int size) {
    c.text((b.x0 + b.x1 - Canvas::width(s) * size) / 2, (b.y0 + b.y1 - 5 * size) / 2, s, color, size);
  };
  const Box panel = tall ? Box{0, kMapH, c.w, c.h} : Box{kMapW, 0, c.w, c.h};
  c.fill(panel, Panel), c.frame(panel, Bevel, Shadow);

  constexpr string_view buttons[] = {"ALL JAPAN", "ZOOM IN", "ZOOM OUT"};
  for (int i = 0; i < 3; ++i) {
    const Box b = buttonBox(i, tall);
    const bool on = focus.on == i && usable(i, v.level), pressed = (on && focus.held) || (!i && !v.level);
    c.fill(b, pressed ? Pressed : Button), c.frame(b, Bevel, Shadow);
    centred(b, buttons[i], pressed || on ? White : usable(i, v.level) ? Text : Muted, scale);
  }

  const string tally = (opened < 10 ? "0" : "") + std::to_string(opened) + "/47";
  if (tall) {
    c.text(kTallX, kTallSquares - 18, "PREFECTURES UNLOCKED", Muted, 2);
    c.text(kMapW - kTallX - 2 * Canvas::width(tally), kTallSquares - 18, tally, White, 2);
    c.text(kTallX, kTallList - 14, "PLACES VISITED", Muted, 2);
  } else {
    centred({kMapW, 10, kW, 25}, "CHIZU", Green, 3);
    c.text(kPanelX, 87, "PREFECTURES", Muted);
    c.text(kPanelX, 94, "UNLOCKED", Muted);
    c.text(kPanelX, 103, tally, White, 2);
    c.text(kPanelX, 148, "PLACES VISITED", Muted);
  }

  for (int i = 0; i < 47; ++i) {
    const Box b = squareBox(i, tall);
    const bool marked = prefectures[i] == focus.prefecture;
    c.fill(b, marked ? White : i < opened ? Green : Off);
    if (!marked) continue;
    // the name is on the map next to the panel, so it never covers the squares
    const string& name = atlas.prefectures[focus.prefecture - 1];
    const int right = kMapW - 3, left = right - Canvas::width(name) * scale - 8 * scale;
    const Box box = tall ? Box{left, kMapH - 25, right, kMapH - 3} : Box{left, b.y0 - 3, right, b.y0 + 8};
    c.fill(box, Ink), c.frame(box, i < opened ? Green : Muted, i < opened ? Green : Muted);
    centred(box, name, White, scale);
  }

  const int end = tall ? count : std::min(count, focus.top + kRows);
  for (int row = focus.top; row < end; ++row) {
    const int i = rows[row];
    const Box b = rowBox(row - focus.top, count, tall);
    const int left = b.x0 + (places[i].ward() && focus.wards ? 6 * scale : 0), y = (b.y0 + b.y1 - 5 * scale) / 2;
    const bool lit = focus.on == i + 3 || focus.chosen == i;
    c.fill({left, y + scale, left + 3 * scale, y + 4 * scale}, lit ? White : Pin);
    // cut off at the edge, the hint has the full name
    const int edge = tall ? b.x1 : count > kRows ? kScrollX - 1 : kW - 2;
    const auto write = [&](int from, string_view s, Color color) {
      while (!s.empty() && from + Canvas::width(s) * scale >= edge) s.remove_suffix(1);
      c.text(from, y, s, color, scale);
    };
    write(left + 6 * scale, places[i].name, lit ? White : Text);
    const int after = left + (10 + Canvas::width(places[i].name)) * scale;
    if (opens(i)) write(after, focus.wards ? "-" : "+", lit ? White : Muted);
    else if (focus.on == i + 3) write(after, tags[i], Muted);
  }
  if (tall || count <= kRows) return;
  if (end < count) c.text(kPanelX, kListY + kRows * kListStep, "+" + std::to_string(count - end) + " MORE", Muted);
  constexpr int length = kRows * kListStep - 4;
  const int bar = std::max(8, length * kRows / count);
  c.rect(kScrollX, kListY, 2, length, Off);
  c.rect(kScrollX, kListY + (length - bar) * focus.top / (count - kRows), 2, bar, Green);
}

// name of the town under the pointer, on top of everything else, visited towns show their pin too
void Chizu::drawHint(Canvas& c, const View& v, const Town& t, int place) const {
  Point p = spot(t, v.level);
  p = {p.x - v.from.x, p.y - v.from.y};
  if (p.x < 0 || p.y < 0 || p.x >= kMapW || p.y >= kMapH) return;
  const bool visited = place >= 0;
  const string_view tag = visited ? string_view(tags[place]) : "";
  const int name = Canvas::width(t.name), w = name + 8 + (tag.empty() ? 0 : Canvas::width(tag) + 4), h = 11;
  const int x = p.x + 6 + w < kMapW ? p.x + 6 : p.x - 5 - w, y = std::clamp(p.y - h / 2, 1, kMapH - h - 1);
  c.rect(x, y, w, h, Ink);
  c.frame({x, y, x + w, y + h}, visited ? Pin : Muted, visited ? Pin : Muted);
  c.text(x + 4, y + 3, t.name, White);
  c.text(x + 8 + name, y + 3, tag, Muted);
  if (visited) drawPins(c, {{p, !v.level, place}}, {0, 0}, place);
}

void Chizu::draw(Canvas& c, const View& v, const Scene& scene, const Focus& focus) const {
  if (v.level) {
    const auto local = [&](Point p) { return Point{p.x - v.from.x, p.y - v.from.y}; };
    drawMap(c, v.level, v.from, {0, 0, kMapW, kMapH}, focus.prefecture);
    for (const Dot& d : scene.dots) {
      const Point p = local(d.at);
      c.rect(p.x - 1, p.y - 1, d.size + 2, d.size + 2, Ink), c.rect(p.x, p.y, d.size, d.size, d.town == focus.dot ? Green : Text);
    }
    for (const Label& l : scene.labels) {
      const Point p = local(l.at);
      for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) c.text(p.x + i, p.y + j, l.name, Ink);
      c.text(p.x, p.y, l.name, l.color);
    }
  } else {
    for (int i = 0; i < int(std::size(kAreas)); ++i) {
      const auto& [lat, lon, w, h, at] = kAreas[i];
      const Box b = bounds(i, 0);
      drawMap(c, 0, {b.x0, b.y0}, {at.x, at.y, at.x + w, at.y + h}, focus.prefecture);
      if (i) c.frame({at.x - 1, at.y - 1, at.x + w + 1, at.y + h + 1}, Coast, Coast);
    }
  }
  drawPins(c, scene.pins, v.from, focus.chosen);
  if (focus.on >= 3) drawHint(c, v, places[focus.on - 3], focus.on - 3);
  else if (focus.dot) drawHint(c, v, *focus.dot);
  drawPanel(c, v, focus);
}
