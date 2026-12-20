// draws a pixel map of japan and lights up the prefectures you have visited
// usage: chizu places.txt map.png [town to zoom in on]
#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "map.hpp"

using Bytes = std::vector<uint8_t>;
using std::string, std::string_view;

constexpr int kMapW = 286, kMapH = 322, kPanelW = 84, kW = kMapW + kPanelW, kScale = 3;

constexpr uint8_t kPacked[] = {
#embed "map.bin"
};

// shades run from dark to bright
enum Color : uint8_t { Sea, Grid, Coast, Ink, Dim, Lit = Dim + 5, DimEdge = Lit + 5, LitEdge, Pin, Glow, White, Text, Muted, Green, Panel, Off, Button, Pressed, Bevel, Shadow, Colors };
constexpr uint32_t kPalette[Colors] = {
    0x07110d, 0x12301f, 0x2a6b48, 0x06100a,
    0x161d1a, 0x1e2723, 0x27322d, 0x313e38, 0x3f4e46,
    0x0f4a26, 0x187036, 0x24994a, 0x3cc96a, 0x86f0a8,
    0x0a120e, 0x062312, 0xfbbf24, 0xfff3c4, 0xe6ffee, 0xbdeccd, 0x5f9a78, 0x4ade80,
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

struct Point { int x, y; };
struct Town { int people, prefecture; bool capital; double lat, lon; string kind, name; };
struct Atlas { std::vector<string> prefectures; std::vector<Town> towns; };

// the whole country at one zoom level: 0 = water, else (prefecture - 1) * 5 + shade + 1
struct Map : Layer {
  const uint8_t* px;

  int at(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h ? px[y * w + x] : 0; }
  int prefecture(int x, int y) const { return (at(x, y) + 4) / 5; }
  bool coast(int x, int y) const { return at(x - 1, y) || at(x + 1, y) || at(x, y - 1) || at(x, y + 1); }
  Point find(double lat, double lon) const {
    const Spot s = project(lat, lon);
    return {int(s.x * std::exp2(zoom)), int(s.y * std::exp2(zoom))};
  }
};

struct Canvas {
  Bytes px = Bytes(kW * kMapH);

  void rect(int x, int y, int w, int h, Color c) {
    for (int j = std::max(y, 0); j < std::min(y + h, kMapH); ++j)
      for (int i = std::max(x, 0); i < std::min(x + w, kW); ++i) px[j * kW + i] = c;
  }

  void frame(int x, int y, int w, int h, Color light, Color dark) {
    rect(x, y, w, 1, light), rect(x, y, 1, h, light);
    rect(x, y + h - 1, w, 1, dark), rect(x + w - 1, y, 1, h, dark);
  }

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

  void button(int y, string_view label, bool pressed) {
    const int x = kMapW + 6, w = kPanelW - 12;
    rect(x, y, w, 13, pressed ? Pressed : Button);
    frame(x, y, w, 13, Bevel, Shadow);
    text(x + (w - text(0, 0, label, Ink, 0)) / 2, y + 4, label, pressed ? White : Text);
  }

  void save(const string& path) const;
};

// minimal palette png
void Canvas::save(const string& path) const {
  Bytes raw;
  for (int y = 0; y < kMapH * kScale; ++y) {
    raw.push_back(0);
    for (int x = 0; x < kW * kScale; ++x) raw.push_back(px[y / kScale * kW + x / kScale]);
  }
  uLongf size = compressBound(raw.size());
  Bytes packed(size);
  compress2(packed.data(), &size, raw.data(), raw.size(), 9);
  packed.resize(size);

  std::ofstream out(path, std::ios::binary);
  const auto number = [](uint32_t n) { return string{char(n >> 24), char(n >> 16), char(n >> 8), char(n)}; };
  const auto chunk = [&](const string& body) {
    out << number(uint32_t(body.size() - 4)) << body << number(uint32_t(crc32(0, reinterpret_cast<const Bytef*>(body.data()), uInt(body.size()))));
  };
  string colors = "PLTE";
  for (uint32_t c : kPalette) colors += number(c).substr(1);
  out << "\x89PNG\r\n\x1a\n";
  chunk("IHDR" + number(kW * kScale) + number(kMapH * kScale) + string("\x08\x03\0\0\0", 5));
  chunk(colors);
  chunk("IDAT" + string(packed.begin(), packed.end()));
  chunk("IEND");
  if (!out.flush()) throw std::runtime_error("cannot write " + path);
}

// copies part of a layer to the canvas, from is the layer position of the top left corner
void drawMap(Canvas& c, const Map& m, Point from, Point to, int w, int h, const std::set<int>& open) {
  const double degree = m.zoom > 5 ? 0.5 : 2;
  const auto line = [&](int x, int y) {
    // water next to land stays clear
    if (!m.at(x, y) && !m.coast(x, y)) c.rect(to.x + x - from.x, to.y + y - from.y, 1, 1, Grid);
  };
  for (int y = from.y; y < from.y + h; ++y)
    for (int x = from.x; x < from.x + w; ++x) {
      const int p = m.prefecture(x, y), right = m.prefecture(x + 1, y), below = m.prefecture(x, y + 1);
      const bool lit = open.contains(p), edge = (right && right != p) || (below && below != p);
      const int color = !p ? (m.coast(x, y) ? Coast : Sea) : edge ? (lit ? LitEdge : DimEdge) : (lit ? Lit : Dim) + (m.at(x, y) - 1) % 5;
      c.rect(to.x + x - from.x, to.y + y - from.y, 1, 1, Color(color));
    }
  for (double d = 20; d < 150; d += degree) {
    const Point p = m.find(std::min(d, 80.0), d);
    if (p.x >= from.x && p.x < from.x + w) for (int y = from.y; y < from.y + h; ++y) line(p.x, y);
    if (p.y >= from.y && p.y < from.y + h) for (int x = from.x; x < from.x + w; ++x) line(x, p.y);
  }
}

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
    if (!best) best = &t;
    else if (t.kind != "-") others += (others.empty() ? "" : "; ") + full(t);
  }
  if (!best) throw std::runtime_error("unknown town: " + text);
  if (!others.empty()) std::cerr << std::format("{}: using {}, not {}\n", text, full(*best), others);
  return *best;
}

// one town per line, # starts a comment
std::vector<Town> loadPlaces(const string& path, const Atlas& atlas) {
  std::ifstream in(path);
  if (!in) throw std::runtime_error("cannot read " + path);
  std::vector<Town> places;
  for (string line; std::getline(in, line);) {
    line.resize(std::min(line.size(), line.find('#')));
    line.erase(line.find_last_not_of(" \t\r") + 1);
    line.erase(0, line.find_first_not_of(" \t"));
    if (!line.empty()) places.push_back(lookup(atlas, line));
  }
  return places;
}

// names for visited towns and prefecture capitals, dots for other large towns
void drawTowns(Canvas& c, const Map& m, Point from, const std::vector<Town>& places, const std::vector<Town>& towns) {
  struct Box { int x0, y0, x1, y1; };
  std::vector<Box> used;
  std::vector<Point> spots;
  const auto local = [&](const Town& t) { const Point p = m.find(t.lat, t.lon); return Point{p.x - from.x, p.y - from.y}; };
  const auto visible = [](Point p) { return p.x >= 3 && p.y >= 3 && p.x < kMapW - 3 && p.y < kMapH - 3; };
  const auto crowded = [&](Point p, int gap) { return std::ranges::any_of(spots, [&](Point q) { return std::hypot(p.x - q.x, p.y - q.y) < gap; }); };
  const auto add = [&](Point p) { spots.push_back(p), used.push_back({p.x - 4, p.y - 4, p.x + 5, p.y + 5}); };
  const auto dot = [&](Point p, int size) { c.rect(p.x - 1, p.y - 1, size + 2, size + 2, Ink), c.rect(p.x, p.y, size, size, Text); };
  const auto label = [&](Point p, string_view name, Color color) {
    const int w = c.text(0, 0, name, color, 0);
    // right of the dot, then left, above and below when there is no room
    for (const auto [x, y] : {Point{p.x + 7, p.y - 2}, {p.x - 6 - w, p.y - 2}, {p.x - w / 2, p.y - 11}, {p.x - w / 2, p.y + 7}}) {
      const Box b{x - 2, y - 2, x + w + 2, y + 7};
      const auto overlaps = [&](const Box& u) { return b.x0 < u.x1 && u.x0 < b.x1 && b.y0 < u.y1 && u.y0 < b.y1; };
      if (b.x0 < 0 || b.y0 < 0 || b.x1 > kMapW || b.y1 > kMapH || std::ranges::any_of(used, overlaps)) continue;
      used.push_back(b);
      for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) c.text(x + i, y + j, name, Ink);
      c.text(x, y, name, color);
      return;
    }
  };

  for (const Town& t : places) if (const Point p = local(t); visible(p)) add(p);
  std::vector<const Town*> capitals;
  for (const Town& t : towns)
    if (const Point p = local(t); t.capital && visible(p) && !crowded(p, 6)) add(p), dot(p, 3), capitals.push_back(&t);
  for (const Town& t : places) if (const Point p = local(t); visible(p)) label(p, t.name, Pin);
  for (const Town* t : capitals) label(local(*t), t->name, White);

  // largest first, well apart and never under a name
  for (const Town& t : towns) {
    const Point p = local(t);
    const auto covers = [&](const Box& b) { return p.x >= b.x0 - 2 && p.x <= b.x1 && p.y >= b.y0 - 2 && p.y <= b.y1; };
    if (t.people > 50000 && visible(p) && !crowded(p, 24) && std::ranges::none_of(used, covers)) spots.push_back(p), dot(p, 2);
  }
}

void drawPin(Canvas& c, Point p, bool small) {
  const Color rings[] = {Ink, Pin, small ? Glow : Ink, Glow};
  for (int i = 0, r = small ? 2 : 3; r >= 0; ++i, --r) c.rect(p.x - r, p.y - r, 2 * r + 1, 2 * r + 1, rings[i]);
}

void drawPanel(Canvas& c, const std::vector<Town>& places, int open, bool zoomed) {
  constexpr int x = kMapW + 8, rows = 15;
  c.rect(kMapW, 0, kPanelW, kMapH, Panel);
  c.frame(kMapW, 0, kPanelW, kMapH, Bevel, Shadow);
  c.text(kMapW + (kPanelW - 3 * c.text(0, 0, "CHIZU", Ink, 0)) / 2, 10, "CHIZU", Green, 3);
  c.button(34, "ALL JAPAN", !zoomed);
  c.button(50, "ZOOM IN", zoomed);
  c.button(66, "ZOOM OUT", false);
  c.text(x, 92, "UNLOCKED", Muted);
  c.text(x, 101, std::format("{:02}/47", open), White, 2);
  for (int i = 0; i < 47; ++i) c.rect(x + i % 12 * 5, 117 + i / 12 * 5, 4, 4, i < open ? Green : Off);
  c.text(x, 148, "VISITED", Muted);
  // newest places are at the end of the file
  const int count = int(places.size()), first = std::max(0, count - rows);
  for (int i = first; i < count; ++i) {
    c.rect(x, 159 + (i - first) * 10, 3, 3, Pin);
    c.text(x + 6, 158 + (i - first) * 10, places[i].name, Text);
  }
  if (first) c.text(x, 158 + rows * 10, std::format("+{} MORE", first), Muted);
}

int main(int argc, char** argv) try {
  if (argc < 3) throw std::runtime_error("usage: chizu places.txt map.png [town to zoom in on]");

  uint32_t packedSize;
  std::memcpy(&packedSize, kPacked, 4);
  uLongf size = packedSize;
  Bytes data(size);
  if (uncompress(data.data(), &size, kPacked + 4, sizeof kPacked - 4) != Z_OK) throw std::runtime_error("broken map data");
  const Map far{kFar, data.data()}, near{kNear, far.px + far.w * far.h};

  Atlas atlas{std::vector<string>(47), {}};
  std::istringstream list(string(near.px + near.w * near.h, far.px + size));
  for (string& p : atlas.prefectures) std::getline(list, p);
  for (Town t; list >> t.people >> t.prefecture >> t.capital >> t.lat >> t.lon >> t.kind && std::getline(list >> std::ws, t.name);) atlas.towns.push_back(t);

  const std::vector<Town> places = loadPlaces(argv[1], atlas);
  std::set<int> open;
  for (const Town& t : places) open.insert(t.prefecture);

  Canvas c;
  if (argc > 3) {
    const Town target = lookup(atlas, argv[3]);
    const Point p = near.find(target.lat, target.lon);
    const Point from{std::clamp(p.x - kMapW / 2, 0, near.w - kMapW), std::clamp(p.y - kMapH / 2, 0, near.h - kMapH)};
    drawMap(c, near, from, {0, 0}, kMapW, kMapH, open);
    drawTowns(c, near, from, places, atlas.towns);
    for (const Town& t : places) if (const Point q = near.find(t.lat, t.lon); q.x - from.x < kMapW) drawPin(c, {q.x - from.x, q.y - from.y}, false);
  } else {
    // okinawa and its islands go in a box in the empty corner
    constexpr int boxW = 116, boxH = 84;
    const Point mainland = far.find(45.8, 128.3), south = far.find(28.6, 122.8);
    drawMap(c, far, mainland, {0, 0}, kMapW, kMapH, open);
    drawMap(c, far, south, {4, 4}, boxW, boxH, open);
    c.frame(3, 3, boxW + 2, boxH + 2, Coast, Coast);
    for (const Town& t : places) {
      const Point q = far.find(t.lat, t.lon);
      const bool island = q.y >= south.y && q.x < south.x + boxW;
      drawPin(c, island ? Point{q.x - south.x + 4, q.y - south.y + 4} : Point{q.x - mainland.x, q.y - mainland.y}, true);
    }
  }
  drawPanel(c, places, int(open.size()), argc > 3);
  c.save(argv[2]);
  std::cout << std::format("{} places, {} of 47 prefectures\n", places.size(), open.size());
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
