// Space Suite — headless REAPER embedded TCP/MCP UI test
// SPDX-License-Identifier: GPL-3.0-or-later
#include <clap/all.h>

#include <dlfcn.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "clap/embedded_layout.hpp"
#include "clap/embedded_ui.hpp"
#include "clap/reaper_embed.hpp"
#include "params.hpp"
#include "value_text.hpp"

namespace {

int gFailures = 0;

bool check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++gFailures;
  return ok;
}

struct FakeBitmap : reaper::IBitmap {
  int w = 0;
  int h = 0;
  std::vector<unsigned int> pixels;
  FakeBitmap(int width, int height)
      : w(width), h(height), pixels(static_cast<size_t>(w) * h, 0u) {}
  unsigned int* getBits() override { return pixels.data(); }
  int getWidth() override { return w; }
  int getHeight() override { return h; }
  int getRowSpan() override { return w; }
  bool resize(int nw, int nh) override {
    w = nw;
    h = nh;
    pixels.assign(static_cast<size_t>(w) * h, 0u);
    return true;
  }
  unsigned long long checksum() const {
    unsigned long long sum = 0;
    for (unsigned int v : pixels) sum += v;
    return sum;
  }
};

bool rectOverlap(double ax, double ay, double aw, double ah, double bx,
                 double by, double bw, double bh) {
  return ax < bx + bw - 0.01 && bx < ax + aw - 0.01 &&
         ay < by + bh - 0.01 && by < ay + ah - 0.01;
}

bool rectContains(double ox, double oy, double ow, double oh, double x,
                  double y, double w, double h) {
  return x >= ox - 0.05 && y >= oy - 0.05 && x + w <= ox + ow + 0.05 &&
         y + h <= oy + oh + 0.05;
}

void checkLayout(double W, double H, bool expectList, const char* mode) {
  const space::embed::Layout L = space::embed::buildLayout(W, H);
  char label[160];
  std::snprintf(label, sizeof(label), "%s %.0fx%.0f uses %s layout", mode, W,
                H, expectList ? "single-column list" : "compact grid");
  check(L.listMode == expectList, label);

  if (expectList) {
    std::snprintf(label, sizeof(label), "%s %.0fx%.0f list is scrollable",
                  mode, W, H);
    check(L.height > H + 0.5, label);
  } else {
    std::snprintf(label, sizeof(label), "%s %.0fx%.0f grid covers the view",
                  mode, W, H);
    check(L.height >= H - 0.01, label);
  }

  std::vector<int> seen(space::P_COUNT, 0);
  bool allReachable = true;
  for (const auto& c : L.cells) {
    if (c.param < space::P_COUNT) {
      ++seen[c.param];
    } else {
      allReachable = false;
    }
  }
  for (uint32_t p = 0; p < space::P_COUNT; ++p) {
    const int want = p == space::P_POWER ? 0 : 1;
    if (seen[p] != want) allReachable = false;
  }
  std::snprintf(label, sizeof(label),
                "%s %.0fx%.0f lays out every non-power control once", mode, W,
                H);
  check(allReachable, label);

  bool inside = true;
  bool insideSection = true;
  for (const auto& c : L.cells) {
    if (c.w <= 0.0 || c.h <= 0.0 || c.x < -0.01 || c.y < -0.01 ||
        c.x + c.w > L.width + 0.01 || c.y + c.h > L.height + 0.01 ||
        c.y < L.headY + L.headH - 0.01) {
      inside = false;
    }
    bool found = false;
    const double cx = c.x + c.w * 0.5;
    const double cy = c.y + c.h * 0.5;
    for (const auto& s : L.sections) {
      if (cx >= s.x && cx <= s.x + s.w && cy >= s.y &&
          cy <= s.y + s.h) {
        if (!rectContains(s.x, s.y, s.w, s.h, c.x, c.y, c.w, c.h)) {
          insideSection = false;
        }
        found = true;
        break;
      }
    }
    if (!found) insideSection = false;
  }
  std::snprintf(label, sizeof(label),
                "%s %.0fx%.0f controls stay inside strip and sections", mode,
                W, H);
  check(inside && insideSection, label);

  bool overlaps = false;
  for (size_t i = 0; i < L.cells.size(); ++i) {
    for (size_t j = i + 1; j < L.cells.size(); ++j) {
      const auto& a = L.cells[i];
      const auto& b = L.cells[j];
      if (rectOverlap(a.x, a.y, a.w, a.h, b.x, b.y, b.w, b.h)) {
        overlaps = true;
      }
    }
  }
  std::snprintf(label, sizeof(label), "%s %.0fx%.0f controls do not overlap",
                mode, W, H);
  check(!overlaps, label);

  bool sectionsOk = true;
  for (const auto& s : L.sections) {
    if (s.w <= 0.0 || s.h <= 0.0 || s.x < -0.01 || s.y < -0.01 ||
        s.x + s.w > L.width + 0.01 || s.y + s.h > L.height + 0.01) {
      sectionsOk = false;
    }
  }
  for (size_t i = 0; i < L.sections.size(); ++i) {
    for (size_t j = i + 1; j < L.sections.size(); ++j) {
      const auto& a = L.sections[i];
      const auto& b = L.sections[j];
      if (rectOverlap(a.x, a.y, a.w, a.h, b.x, b.y, b.w, b.h)) {
        sectionsOk = false;
      }
    }
  }
  std::snprintf(label, sizeof(label),
                "%s %.0fx%.0f sections stay inside strip without overlap",
                mode, W, H);
  check(sectionsOk, label);

  if (L.meterRect.w > 0.0 && L.meterRect.h > 0.0) {
    bool meterOk = L.meterRect.x >= 0.0 && L.meterRect.y >= 0.0 &&
                   L.meterRect.x + L.meterRect.w <= L.width + 0.01 &&
                   L.meterRect.y + L.meterRect.h <= L.height + 0.01;
    for (const auto& c : L.cells) {
      if (rectOverlap(L.meterRect.x, L.meterRect.y, L.meterRect.w,
                      L.meterRect.h, c.x, c.y, c.w, c.h)) {
        meterOk = false;
      }
    }
    std::snprintf(label, sizeof(label),
                  "%s %.0fx%.0f meter sits beside controls without overlap",
                  mode, W, H);
    check(meterOk, label);
  }
}

const space::embed::Cell* findCell(const space::embed::Layout& L,
                                   uint32_t param) {
  for (const auto& c : L.cells) {
    if (c.param == param) return &c;
  }
  return nullptr;
}

const clap_host_t kHost = [] {
  clap_host_t h{};
  h.clap_version = CLAP_VERSION;
  h.name = "space-suite-embed-test";
  h.vendor = "tylorismusic";
  h.url = "https://example.invalid";
  h.version = "0";
  return h;
}();

} // namespace

int main(int argc, char** argv) {
  using namespace space;

  // --- Layout: list and grid modes, all controls, no overlaps ---------------
  for (double w : {76.0, 100.0, 139.0}) {
    checkLayout(w, 152.0, true, "narrow");
  }
  for (double w : {140.0, 170.0, 260.0, 320.0}) {
    checkLayout(w, 620.0, false, "wide");
  }
  checkLayout(140.0, 152.0, false, "short-wide");

  // --- Value formatting comes from value_text.hpp ---------------------------
  {
    Shared shared;
    check(formatParamValue(shared, P_REVERB_DECAY, 2.4) == "2.40 s",
          "decay formats as seconds");
    check(formatParamValue(shared, P_DELAY_MODE, 1.0) == "Tape",
          "delay mode formats from labels");
    check(formatParamValue(shared, P_INPUT, 0.0) == "+0.0 dB",
          "input trim formats as signed dB");
    check(formatParamValue(shared, P_MOD_RATE, 0.35) == "0.35 Hz",
          "mod rate formats as Hz");
    check(formatParamValue(shared, P_REVERB_MODE, 2.0) == "Hall",
          "reverb mode formats from labels");
    check(formatParamValue(shared, P_BPM, 120.0) == "120 BPM",
          "BPM formats with unit");
    check(embed_detail::formatEmbeddedValue(shared, P_REVERB_DECAY, 2.4) ==
              "2.40 s",
          "embedded uses the same value formatter");
    check(embed_detail::pillLabel(P_DELAY_MODE, "", shared) == "DIGITAL",
          "pill label cycles delay modes");
    shared.set(P_DELAY_MODE, 3.0);
    check(embed_detail::pillLabel(P_DELAY_MODE, "", shared) == "P-PONG",
          "long delay mode has a short pill label");
    shared.set(P_REVERB_FREEZE, 1.0);
    check(embed_detail::pillLabel(P_REVERB_FREEZE, "FREEZE", shared) ==
              "FREEZE",
          "toggle pill keeps its short label");
  }

  // --- Direct headless EmbeddedPanel interaction -----------------------------
  {
    EmbeddedPanel panel;
    if (argc > 2) panel.setResourceDir(argv[2]);
    Shared shared;

    check(panel.handle(shared, reaper::WM_IS_SUPPORTED, nullptr, nullptr) ==
              1,
          "embedded UI reports supported");
    check(panel.handle(shared, reaper::WM_NOBORDER, nullptr, nullptr) == 1,
          "embedded UI requests no border");
    reaper::SizeHints hints{};
    hints.flags = 2;  // MCP
    check(panel.handle(shared, reaper::WM_GETMINMAXINFO, nullptr, &hints) ==
              1,
          "embedded UI returns MCP size hints");
    check(hints.preferred_aspect > 0 && hints.minimum_aspect > 0 &&
              hints.preferred_aspect >= hints.minimum_aspect &&
              hints.min_width <= 72 && hints.min_height <= 64,
          "size hints keep minimums small and request a tall strip");

    FakeBitmap bitmap(170, 680);
    reaper::DrawInfo draw{};
    draw.context = 2;  // MCP
    draw.dpi = 256;
    draw.width = bitmap.w;
    draw.height = bitmap.h;
    check(panel.handle(shared, reaper::WM_CREATE, nullptr, nullptr) == 0,
          "WM_CREATE prepares embedded UI");
    check(panel.handle(shared, reaper::WM_PAINT, &bitmap, &draw) == 1,
          "embedded UI paints into fake bitmap");
    check(bitmap.checksum() != 0, "painted embedded bitmap has content");

    draw.flags = reaper::kDrawInfoPaintOptional;
    check(panel.handle(shared, reaper::WM_PAINT, &bitmap, &draw) == 0,
          "optional repaint skips unchanged strip");
    draw.flags = 0;

    const embed::Layout grid = panel.layout();
    check(!grid.listMode && grid.height >= 679.0,
          "direct panel uses compact grid at 170 px");

    // Knob drag + live value bubble paint.
    const embed::Cell* sizeCell = findCell(grid, P_REVERB_SIZE);
    if (check(sizeCell != nullptr, "grid lays out reverb size knob")) {
      const double before = shared.get(P_REVERB_SIZE);
      draw.mouse_x = static_cast<int>(sizeCell->x + sizeCell->w * 0.5);
      draw.mouse_y = static_cast<int>(sizeCell->y + sizeCell->h * 0.5);
      check(panel.handle(shared, reaper::WM_LBUTTONDOWN, nullptr, &draw) != 0,
            "knob mouse down is handled");
      draw.mouse_y -= 40;
      check(panel.handle(shared, reaper::WM_MOUSEMOVE, nullptr, &draw) != 0,
            "knob drag motion is handled");
      const double during = shared.get(P_REVERB_SIZE);
      check(during > before + 5.0, "knob drag changes reverb size");
      check(shared.anyDirty(), "knob edit marks shared parameters dirty");
      draw.flags = reaper::kDrawInfoPaintOptional;
      check(panel.handle(shared, reaper::WM_PAINT, &bitmap, &draw) == 1,
            "dragging repaints with optional flag");
      check(bitmap.checksum() != 0, "drag value bubble paint is non-empty");
      draw.flags = 0;
      check(panel.handle(shared, reaper::WM_LBUTTONUP, nullptr, &draw) != 0,
            "knob release is handled");
    }

    // Pill toggle and cycle controls.
    auto clickCell = [&](uint32_t param) -> bool {
      const embed::Layout L = panel.layout();
      const embed::Cell* c = findCell(L, param);
      if (!c) return false;
      draw.mouse_x = static_cast<int>(c->x + c->w * 0.5);
      draw.mouse_y = static_cast<int>(c->y + c->h * 0.5);
      const auto down =
          panel.handle(shared, reaper::WM_LBUTTONDOWN, nullptr, &draw);
      panel.handle(shared, reaper::WM_LBUTTONUP, nullptr, &draw);
      return down != 0;
    };

    check(shared.get(P_DELAY_ON) == 1.0, "delay starts on");
    check(clickCell(P_DELAY_ON) && shared.get(P_DELAY_ON) == 0.0,
          "pill toggles delay off");
    check(clickCell(P_REVERB_FREEZE) && shared.get(P_REVERB_FREEZE) == 1.0,
          "pill toggles reverb freeze on");
    check(shared.get(P_DELAY_MODE) == 0.0, "delay mode starts at Digital");
    check(clickCell(P_DELAY_MODE) && shared.get(P_DELAY_MODE) == 1.0,
          "pill cycles delay mode to Tape");
    panel.reset();
    draw.width = bitmap.w;
    draw.height = bitmap.h;
    check(clickCell(P_REVERB_MODE) && shared.get(P_REVERB_MODE) == 1.0,
          "pill cycles reverb mode to Room");
    check(clickCell(P_DELAY_DIV) && shared.get(P_DELAY_DIV) == 4.0,
          "pill cycles delay division");
    check(clickCell(P_BYPASS) && shared.get(P_BYPASS) == 1.0,
          "pill toggles bypass on");
    panel.reset();

    // Fader drag changes output trim across its -18..+18 dB range.
    if (const embed::Cell* out = findCell(grid, P_OUTPUT)) {
      const double before = shared.get(P_OUTPUT);
      draw.width = bitmap.w;
      draw.height = bitmap.h;
      draw.mouse_x = static_cast<int>(out->x + out->w * 0.55);
      draw.mouse_y = static_cast<int>(out->y + out->h * 0.5);
      const auto down =
          panel.handle(shared, reaper::WM_LBUTTONDOWN, nullptr, &draw);
      check(down != 0, "fader mouse down is handled");
      draw.mouse_y -= 30;
      panel.handle(shared, reaper::WM_MOUSEMOVE, nullptr, &draw);
      panel.handle(shared, reaper::WM_LBUTTONUP, nullptr, &draw);
      check(shared.get(P_OUTPUT) > before + 1.0,
            "fader drag raises output trim");
    }

    // Wheel adjusts a knob in the grid layout and scrolls in list mode.
    {
      const double before = shared.get(P_REVERB_TONE);
      draw.mouse_x = static_cast<int>(sizeCell->x + sizeCell->w * 0.5);
      draw.mouse_y = static_cast<int>(sizeCell->y + sizeCell->h * 0.5);
      // Reuse a TONE cell position instead of SIZE.
      if (const embed::Cell* tone = findCell(panel.layout(), P_REVERB_TONE)) {
        draw.mouse_x = static_cast<int>(tone->x + tone->w * 0.5);
        draw.mouse_y = static_cast<int>(tone->y + tone->h * 0.5);
      }
      draw.mousewheel_amt = 120;
      const auto r =
          panel.handle(shared, reaper::WM_MOUSEWHEEL, nullptr, &draw);
      check(r != 0 && std::fabs(shared.get(P_REVERB_TONE) - before) > 0.1,
            "wheel adjusts knob in grid layout");
      draw.mousewheel_amt = 0;
    }

    // Double-click anywhere requests opening the full editor.
    panel.reset();
    draw.width = bitmap.w;
    draw.height = bitmap.h;
    draw.mouse_x = 90;
    draw.mouse_y = 12;
    check(panel.handle(shared, reaper::WM_LBUTTONDBLCLK, nullptr, &draw) != 0,
          "WM_LBUTTONDBLCLK is consumed");
    check(panel.consumeOpenUi(), "double-click requests open full editor");
    check(!panel.consumeOpenUi(), "open request is consumed once");
    panel.reset();
    panel.handle(shared, reaper::WM_LBUTTONDOWN, nullptr, &draw);
    panel.handle(shared, reaper::WM_LBUTTONDOWN, nullptr, &draw);
    check(panel.consumeOpenUi(),
          "two plain button-downs also request open full editor");

    reaper::DrawInfo destroyInfo{};
    panel.handle(shared, reaper::WM_DESTROY, nullptr, &destroyInfo);
  }

  // --- Narrow list-mode paint and wheel scrolling ---------------------------
  {
    EmbeddedPanel narrow;
    if (argc > 2) narrow.setResourceDir(argv[2]);
    Shared shared;
    FakeBitmap bitmap(100, 160);
    reaper::DrawInfo draw{};
    draw.context = 2;
    draw.width = bitmap.w;
    draw.height = bitmap.h;
    check(narrow.handle(shared, reaper::WM_PAINT, &bitmap, &draw) == 1,
          "narrow embedded strip paints");
    check(bitmap.checksum() != 0, "narrow strip bitmap has content");
    const embed::Layout list = narrow.layout();
    check(list.listMode && list.height > 160.0,
          "narrow strip builds scrollable single-column list");
    check(narrow.scrollOffset() == 0.0, "narrow strip starts at top");
    draw.mouse_x = 50;
    draw.mouse_y = 80;
    draw.mousewheel_amt = -120;
    const auto scrolled =
        narrow.handle(shared, reaper::WM_MOUSEWHEEL, nullptr, &draw);
    check(scrolled != 0 && narrow.scrollOffset() > 0.0,
          "wheel scrolls the narrow list strip");
    const double offset = narrow.scrollOffset();
    draw.mousewheel_amt = 120;
    narrow.handle(shared, reaper::WM_MOUSEWHEEL, nullptr, &draw);
    check(narrow.scrollOffset() < offset,
          "reverse wheel scrolls the list strip back");
    draw.mousewheel_amt = 0;
    reaper::DrawInfo destroyInfo{};
    narrow.handle(shared, reaper::WM_DESTROY, nullptr, &destroyInfo);
  }

  // --- CLAP extension through dlopen ----------------------------------------
  if (argc < 2) {
    check(false, "missing SpaceSuite.clap path argument");
  } else {
    void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (check(lib != nullptr, lib ? "dlopen SpaceSuite.clap" : dlerror())) {
      auto* entry = static_cast<const clap_plugin_entry_t*>(
          dlsym(lib, "clap_entry"));
      if (check(entry != nullptr, "clap_entry symbol") &&
          check(entry->init(argv[1]), "clap entry init")) {
        const auto* factory = static_cast<const clap_plugin_factory_t*>(
            entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
        if (check(factory != nullptr, "CLAP factory")) {
          const clap_plugin_descriptor_t* desc =
              factory->get_plugin_descriptor(factory, 0);
          if (check(desc != nullptr, "CLAP descriptor")) {
            const clap_plugin_t* plugin =
                factory->create_plugin(factory, &kHost, desc->id);
            if (check(plugin != nullptr, "CLAP create_plugin") &&
                check(plugin->init(plugin), "CLAP plugin init")) {
              const auto* embed = static_cast<const reaper::EmbedUI*>(
                  plugin->get_extension(plugin, reaper::kExtensionId));
              if (check(embed != nullptr,
                        "CLAP exposes cockos.reaper_embedui")) {
                check(embed->inline_editor(plugin, reaper::WM_IS_SUPPORTED,
                                           nullptr, nullptr) == 1,
                      "CLAP embedded WM_IS_SUPPORTED");
                check(embed->inline_editor(plugin, reaper::WM_NOBORDER,
                                           nullptr, nullptr) == 1,
                      "CLAP embedded WM_NOBORDER");
                for (int ctx : {0, 1, 2}) {
                  reaper::SizeHints h{};
                  h.flags = ctx;
                  const auto ok = embed->inline_editor(
                      plugin, reaper::WM_GETMINMAXINFO, nullptr, &h);
                  check(ok == 1 && h.preferred_aspect > 0 &&
                            h.preferred_aspect <= 32768 &&
                            h.minimum_aspect > 0 &&
                            h.preferred_aspect >= h.minimum_aspect &&
                            h.min_width <= 72 && h.min_height <= 64,
                        "CLAP embedded WM_GETMINMAXINFO is valid");
                }

                FakeBitmap bitmap(170, 680);
                reaper::DrawInfo draw{};
                draw.context = 2;
                draw.dpi = 256;
                draw.width = bitmap.w;
                draw.height = bitmap.h;
                check(embed->inline_editor(plugin, reaper::WM_PAINT, &bitmap,
                                           &draw) == 1,
                      "CLAP embedded WM_PAINT");
                check(bitmap.checksum() != 0,
                      "CLAP embedded paint is non-empty");

                const auto* params =
                    static_cast<const clap_plugin_params_t*>(
                        plugin->get_extension(plugin, CLAP_EXT_PARAMS));
                if (check(params != nullptr, "CLAP params extension")) {
                  const embed::Layout L = embed::buildLayout(170.0, 680.0);
                  const embed::Cell* sizeCell = findCell(L, P_REVERB_SIZE);
                  if (check(sizeCell != nullptr,
                            "CLAP grid lays out reverb size knob")) {
                    double before = 0.0;
                    double after = 0.0;
                    params->get_value(plugin, P_REVERB_SIZE, &before);
                    draw.mouse_x = static_cast<int>(sizeCell->x + sizeCell->w * 0.5);
                    draw.mouse_y = static_cast<int>(sizeCell->y + sizeCell->h * 0.5);
                    embed->inline_editor(plugin, reaper::WM_LBUTTONDOWN, nullptr,
                                         &draw);
                    draw.mouse_y -= 40;
                    embed->inline_editor(plugin, reaper::WM_MOUSEMOVE, nullptr,
                                         &draw);
                    embed->inline_editor(plugin, reaper::WM_LBUTTONUP, nullptr,
                                         &draw);
                    params->get_value(plugin, P_REVERB_SIZE, &after);
                    check(after > before + 1.0,
                          "CLAP embedded drag changes reverb size");
                  }

                  const embed::Cell* freezeCell =
                      findCell(L, P_REVERB_FREEZE);
                  if (check(freezeCell != nullptr,
                            "CLAP grid lays out reverb freeze pill")) {
                    draw.mouse_x = static_cast<int>(freezeCell->x + freezeCell->w * 0.5);
                    draw.mouse_y = static_cast<int>(freezeCell->y + freezeCell->h * 0.5);
                    embed->inline_editor(plugin, reaper::WM_LBUTTONDOWN, nullptr,
                                         &draw);
                    embed->inline_editor(plugin, reaper::WM_LBUTTONUP, nullptr,
                                         &draw);
                    double freeze = 0.0;
                    params->get_value(plugin, P_REVERB_FREEZE, &freeze);
                    check(freeze == 1.0,
                          "CLAP embedded pill toggles reverb freeze");
                  }

                  const embed::Cell* modeCell = findCell(L, P_DELAY_MODE);
                  if (check(modeCell != nullptr,
                            "CLAP grid lays out delay mode pill")) {
                    draw.mouse_x = static_cast<int>(modeCell->x + modeCell->w * 0.5);
                    draw.mouse_y = static_cast<int>(modeCell->y + modeCell->h * 0.5);
                    embed->inline_editor(plugin, reaper::WM_LBUTTONDOWN, nullptr,
                                         &draw);
                    embed->inline_editor(plugin, reaper::WM_LBUTTONUP, nullptr,
                                         &draw);
                    double mode = 0.0;
                    params->get_value(plugin, P_DELAY_MODE, &mode);
                    check(mode == 1.0,
                          "CLAP embedded pill cycles delay mode");
                  }

                  draw.flags = reaper::kDrawInfoPaintOptional;
                  check(embed->inline_editor(plugin, reaper::WM_PAINT, &bitmap,
                                             &draw) == 1,
                        "CLAP embedded optional repaint after edit");
                  draw.flags = 0;
                }
              }
              plugin->destroy(plugin);
            }
          }
        }
        entry->deinit();
      }
      dlclose(lib);
    }
  }

  std::printf("%d failure(s)\n", gFailures);
  return gFailures == 0 ? 0 : 1;
}
