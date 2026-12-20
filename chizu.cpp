// draws the map to a png file
// usage: chizu places.txt map.png [town to zoom in on]
#include <fstream>
#include <iostream>
#include <iterator>

#include "chizu.hpp"

constexpr int kScale = 3;

// minimal palette png
void save(const Canvas& c, const string& path) {
  Bytes raw;
  for (int y = 0; y < kMapH * kScale; ++y) {
    raw.push_back(0);
    for (int x = 0; x < kW * kScale; ++x) raw.push_back(c.px[y / kScale * kW + x / kScale]);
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
  for (uint32_t color : kPalette) colors += number(color).substr(1);
  out << "\x89PNG\r\n\x1a\n";
  chunk("IHDR" + number(kW * kScale) + number(kMapH * kScale) + string("\x08\x03\0\0\0", 5));
  chunk(colors);
  chunk("IDAT" + string(packed.begin(), packed.end()));
  chunk("IEND");
  if (!out.flush()) throw std::runtime_error("cannot write " + path);
}

int main(int argc, char** argv) try {
  if (argc < 3) throw std::runtime_error("usage: chizu places.txt map.png [town to zoom in on]");
  std::ifstream in(argv[1]);
  if (!in) throw std::runtime_error(string("cannot read ") + argv[1]);
  const Chizu chizu(string(std::istreambuf_iterator<char>(in), {}));

  const View view = argc > 3 ? chizu.viewOf(lookup(chizu.atlas, argv[3]), kTownLevel) : View{};
  Canvas c;
  chizu.draw(c, view, chizu.layout(view.area, view.level), {});
  save(c, argv[2]);
  std::cout << chizu.places.size() << " places, " << chizu.open.count() << " of 47 prefectures\n";
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
