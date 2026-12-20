// browser version: index.html sends the input here and shows the pixels
#include <emscripten.h>

#include <memory>

#include "chizu.hpp"

// cursor names are in the same order in index.html
enum Cursor { Arrow, Hand, ZoomIn, Grab, Grabbing };

// how close to a pin or dot counts as on it, fingers are less exact
constexpr int kReach[] = {6, 10};

struct App {
  Chizu chizu;
  View view;
  Scene scene;
  Canvas canvas;
  Focus focus;
  Point pressed{}, start{};
  int startTop = 0;
  bool down = false, moved = false;
  std::vector<uint32_t> rgba;

  explicit App(string_view places) : chizu(places), scene(chizu.layout(0, 0)) {}

  void show(View next, int chosen) {
    next = chizu.clamped(next);
    if (!next.level) chosen = -1;
    if (next.area != view.area || next.level != view.level || chosen != focus.chosen) scene = chizu.layout(next.area, next.level, chosen), focus.dot = nullptr;
    view = next, focus.chosen = chosen;
  }
  void show(View next) { show(next, focus.chosen); }

  void scroll(int top) { focus.top = std::clamp(top, 0, focus.tall ? 0 : std::max(0, int(chizu.rows(focus.wards).size()) - kRows)); }

  bool onPanel(Point p) const { return focus.tall ? p.y >= kMapH : p.x >= kMapW; }

  // how far the pointer is from a spot on the map
  int distance(Point p, Point spot) const { return std::max(std::abs(spot.x - view.from.x - p.x), std::abs(spot.y - view.from.y - p.y)); }

  // what is under the pointer, see Focus
  int at(Point p) const {
    if (onPanel(p)) return panelAt(p, chizu.rows(focus.wards), focus);
    int best = -1, reach = kReach[focus.tall];
    for (const Mark& pin : scene.pins) if (const int d = distance(p, pin.at); d < reach) reach = d, best = pin.place + 3;
    return best;
  }

  void point(Point p) {
    focus.on = at(p), focus.dot = nullptr, focus.prefecture = chizu.squareAt(p, focus.tall);
    if (focus.on >= 0 || onPanel(p)) return;
    int reach = kReach[focus.tall];
    for (const Dot& dot : scene.dots) if (const int d = distance(p, dot.at); d < reach) reach = d, focus.dot = dot.town;
  }

  // one step in or out, the spot under the pointer stays where it is
  void zoom(int step, Point p) {
    const int level = std::clamp(view.level + step, 0, kLevels - 1);
    if (level == view.level) return;
    if (!level) return show({});
    View next{level, view.area};
    Point from = view.from;
    if (!view.level) {
      for (int i = 0; i < int(std::size(kAreas)); ++i) {
        const auto& [lat, lon, w, h, at] = kAreas[i];
        const Box b = chizu.bounds(i, 0);
        if (Box{at.x, at.y, at.x + w, at.y + h}.contains(p)) next.area = i, from = {b.x0 - at.x, b.y0 - at.y};
      }
    }
    const double size = std::exp2(kLayers[level].zoom - kLayers[view.level].zoom);
    next.from = {int((from.x + p.x + 0.5) * size) - p.x, int((from.y + p.y + 0.5) * size) - p.y};
    show(next);
  }

  void click(Point p) {
    const int on = at(p), town = on - 3;
    if (!onPanel(p)) {
      if (on >= 0) {
        // bring it into the list too
        if (chizu.places[town].ward()) focus.wards = true;
        const std::vector<int> rows = chizu.rows(focus.wards);
        if (const int row = int(std::ranges::find(rows, town) - rows.begin()); row < focus.top || row >= focus.top + kRows) scroll(row - kRows / 2);
        zoom(1, p), show(view, town);
      } else if (view.level < kLevels - 1) zoom(1, p);
      else show(view, -1);
    } else if (on >= 3) {
      // the first click on tokyo opens it, the next one closes it
      if (chizu.opens(town)) focus.wards = !focus.wards || focus.chosen != town, scroll(focus.top);
      show(chizu.viewOf(chizu.places[town], std::max(view.level, kTownLevel)), town);
    } else if (on == 0) show({});
    // from the whole map the button goes to the newest place
    else if (on == 1 && !view.level && !chizu.places.empty()) show(chizu.viewOf(chizu.newest, 1));
    else if (on > 0) zoom(on == 1 ? 1 : -1, {kMapW / 2, kMapH / 2});
  }

  Cursor cursor(Point p) const {
    if (down && moved && view.level && !onPanel(pressed)) return Grabbing;
    if (focus.on >= 0) return usable(focus.on, view.level) ? Hand : Arrow;
    return onPanel(p) ? Arrow : view.level < kLevels - 1 ? ZoomIn : Grab;
  }

  bool onList(Point p) const { return !focus.tall && p.x >= kMapW && p.y >= kListY - 2; }

  void press(Point p) {
    pressed = p, start = view.from, startTop = focus.top, down = true, moved = false;
    point(p), focus.held = true;
  }

  void move(Point p) {
    if (!down) return point(p);
    if (std::hypot(p.x - pressed.x, p.y - pressed.y) > 3) moved = true;
    if (onList(pressed)) {
      if (!moved) return;
      // the bar moves with the pointer, the names against it
      const int rows = pressed.x >= kScrollX - 3 ? (p.y - pressed.y) * int(chizu.rows(focus.wards).size()) / (kRows * kListStep) : (pressed.y - p.y) / kListStep;
      scroll(startTop + rows), focus.on = -1;
    } else if (onPanel(pressed)) focus.held = at(p) == focus.on;
    else if (moved) {
      focus.on = -1, focus.dot = nullptr;
      if (view.level) show({view.level, view.area, {start.x + pressed.x - p.x, start.y + pressed.y - p.y}});
    }
  }

  void release(Point p) {
    const bool button = onPanel(pressed) && !onList(pressed);
    if (down && (button ? at(p) >= 0 && at(p) == focus.on : !moved)) click(p);
    cancel();
    point(p);
  }

  // a finger is gone after a tap, but the name it brought up stays
  void lift() { focus.on = -1; }

  // the panel goes below the map or next to it
  void arrange(bool tall) { focus.tall = tall, focus.top = 0; }

  void cancel() { down = moved = false, focus.on = -1, focus.dot = nullptr, focus.prefecture = 0, focus.held = false; }

  const uint32_t* draw() {
    const int w = focus.tall ? kMapW : kW, h = focus.tall ? tallHeight(int(chizu.rows(focus.wards).size())) : kMapH;
    if (canvas.w != w || canvas.h != h) canvas = {w, h};
    chizu.draw(canvas, view, scene, focus);
    rgba.resize(canvas.px.size());
    // the browser wants red in the lowest byte
    std::ranges::transform(canvas.px, rgba.begin(), [](uint8_t i) {
      const uint32_t c = kPalette[i];
      return 0xff000000 | (c & 0xff) << 16 | (c & 0xff00) | c >> 16;
    });
    return rgba.data();
  }
};

std::unique_ptr<App> app;

extern "C" {
EMSCRIPTEN_KEEPALIVE void start(const char* places) { app = std::make_unique<App>(places); }
EMSCRIPTEN_KEEPALIVE void press(int x, int y) { app->press({x, y}); }
EMSCRIPTEN_KEEPALIVE void release(int x, int y) { app->release({x, y}); }
EMSCRIPTEN_KEEPALIVE void cancel() { app->cancel(); }
EMSCRIPTEN_KEEPALIVE void lift() { app->lift(); }
EMSCRIPTEN_KEEPALIVE void arrange(int tall) { app->arrange(tall); }
EMSCRIPTEN_KEEPALIVE int width() { return app->canvas.w; }
EMSCRIPTEN_KEEPALIVE int height() { return app->canvas.h; }
EMSCRIPTEN_KEEPALIVE int move(int x, int y) { return app->move({x, y}), app->cursor({x, y}); }
EMSCRIPTEN_KEEPALIVE void zoom(int step, int x, int y) { app->zoom(step, {x, y}); }
EMSCRIPTEN_KEEPALIVE void scroll(int rows) { app->scroll(app->focus.top + rows); }
EMSCRIPTEN_KEEPALIVE int pan(int x, int y) {
  const auto& [level, area, from] = app->view;
  if (level) app->show({level, area, {from.x + x, from.y + y}});
  return level;
}
EMSCRIPTEN_KEEPALIVE const uint32_t* draw() { return app->draw(); }
}
