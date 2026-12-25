// Space Suite — REAPER TCP/MCP embedded layout
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Geometry-only layout for the mixer-strip view.  Narrow slots (< 140 px) use
// one large control per scrollable row with label and live value beside it;
// wider slots use a compact three-column grid.  Sections follow the actual
// signal flow: INPUT -> MOD -> DELAY -> REVERB -> OUTPUT.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <vector>

#include "params.hpp"

namespace space {
namespace embed {

enum class Kind { Knob, Pill, Fader };
constexpr double kListThreshold = 140.0;

struct Cell {
  Kind kind = Kind::Knob;
  uint32_t param = 0;
  const char* label = "";
  double x = 0.0, y = 0.0, w = 0.0, h = 0.0;
};
struct Section {
  const char* title = "";
  double x = 0.0, y = 0.0, w = 0.0, h = 0.0;
};
struct Rect {
  double x = 0.0, y = 0.0, w = 0.0, h = 0.0;
};
struct Layout {
  double width = 0.0, height = 0.0;
  double pad = 0.0, headY = 0.0, headH = 0.0, innerX = 0.0, innerW = 0.0;
  double boxX = 0.0, boxW = 0.0, secHeadH = 0.0, pillH = 0.0, rowGap = 0.0;
  double boxPad = 0.0, knobH = 0.0, faderH = 0.0;
  bool listMode = false;
  Rect powerRect, busRect, meterRect;
  std::vector<Cell> cells;
  std::vector<Section> sections;
};

inline double clampd(double v, double lo, double hi) {
  return std::max(lo, std::min(v, hi));
}

// Space Suite has no peer bus selector in its shared parameter table.
inline bool hasBus() { return false; }

struct RowItem {
  Kind kind;
  uint32_t param;
  const char* label;
};

inline void fillHeader(Layout& L, double W, double H) {
  L.width = W;
  L.pad = clampd(W * 0.035, 3.0, 9.0);
  L.innerX = L.pad;
  L.innerW = std::max(10.0, W - 2.0 * L.pad - 9.0);
  L.headY = L.pad * 0.6;
  L.headH = clampd(H * 0.040, 22.0, 30.0);
  L.powerRect = {L.innerX, L.headY, L.headH, L.headH};
}

inline void addKnobRow(Layout& L, double cx, double cellW, double& ry,
                       double rowH, double rowGap,
                       std::initializer_list<RowItem> items) {
  int idx = 0;
  for (const RowItem& it : items) {
    const double cellX = cx + idx * cellW;
    if (it.kind == Kind::Pill) {
      const double ph = clampd(rowH * 0.42, 16.0, 24.0);
      const double pw = std::min(cellW * 0.88, 72.0);
      const double px = cellX + (cellW - pw) * 0.5;
      const double py = ry + (rowH - ph) * 0.5 - std::min(4.0, rowH * 0.08);
      L.cells.push_back({Kind::Pill, it.param, it.label, px, py, pw, ph});
    } else {
      L.cells.push_back({Kind::Knob, it.param, it.label, cellX, ry, cellW, rowH});
    }
    ++idx;
  }
  ry += rowH + rowGap;
}

inline void addStrip(Layout& L, double cx, double cw, double W, double& ry,
                     double pillH, double rowGap,
                     std::initializer_list<RowItem> items) {
  const int n = static_cast<int>(items.size());
  const double gap = clampd(W * 0.008, 1.0, 2.0);
  const double pw = (cw - gap * (n - 1)) / n;
  int idx = 0;
  for (const RowItem& it : items) {
    L.cells.push_back({Kind::Pill, it.param, it.label,
                       cx + idx * (pw + gap), ry, pw, pillH});
    ++idx;
  }
  ry += pillH + rowGap;
}

inline Layout buildGridLayout(double W, double viewH) {
  Layout L;
  fillHeader(L, W, viewH);
  L.listMode = false;

  const double sectionGap = clampd(W * 0.02, 2.0, 4.0);
  L.secHeadH = clampd(W * 0.075, 11.0, 16.0);
  L.pillH = clampd(W * 0.075, 14.0, 20.0);
  L.rowGap = clampd(W * 0.012, 1.0, 2.5);
  L.boxPad = clampd(W * 0.02, 1.0, 3.0);
  L.boxX = L.innerX;
  L.boxW = L.innerW;

  const double bodyTop = L.headY + L.headH + L.pad * 0.5;
  // 9 knob rows, 4 pill strips, 5 sections, 1 fader, 9 inner row gaps.
  const double fixed = 4.0 * L.pillH + 5.0 * L.secHeadH +
                       4.0 * sectionGap + 10.0 * L.boxPad +
                       9.0 * L.rowGap;
  const double minFader = clampd(viewH * 0.14, 64.0, 110.0);
  double knobH = (viewH - L.pad - bodyTop - fixed - minFader) / 9.0;
  knobH = clampd(knobH, 26.0, 64.0);
  double H = bodyTop + fixed + 9.0 * knobH + minFader + L.pad;
  if (viewH > H) H = viewH;
  double faderH = H - L.pad - bodyTop - fixed - 9.0 * knobH;
  if (faderH < minFader) faderH = minFader;
  L.height = H;
  L.knobH = knobH;
  L.faderH = faderH;

  const double cx = L.boxX + L.boxPad;
  const double cw = L.boxW - 2.0 * L.boxPad;
  const double cellW = cw / 3.0;
  double y = bodyTop;
  auto section = [&](const char* title, double height) {
    Section s;
    s.title = title;
    s.x = L.boxX;
    s.y = y;
    s.w = L.boxW;
    s.h = height;
    L.sections.push_back(s);
    const double rowY = y + L.secHeadH + L.boxPad;
    y += height + sectionGap;
    return rowY;
  };
  auto hFor = [&](int knobRows, int strips, bool fader = false) {
    const int rows = knobRows + strips + (fader ? 1 : 0);
    return L.secHeadH + 2.0 * L.boxPad + knobRows * L.knobH +
           strips * L.pillH + (fader ? L.faderH : 0.0) +
           (rows > 0 ? (rows - 1) * L.rowGap : 0.0);
  };
  auto row = [&](double& ry, std::initializer_list<RowItem> items) {
    addKnobRow(L, cx, cellW, ry, L.knobH, L.rowGap, items);
  };
  auto strip = [&](double& ry, std::initializer_list<RowItem> items) {
    addStrip(L, cx, cw, W, ry, L.pillH, L.rowGap, items);
  };

  // INPUT (global input trim and wet/dry mix).
  {
    double ry = section("INPUT", hFor(1, 0));
    row(ry, {{Kind::Knob, P_INPUT, "INPUT"},
             {Kind::Knob, P_MIX, "MIX"}});
  }
  // MOD
  {
    double ry = section("MOD", hFor(2, 1));
    strip(ry, {{Kind::Pill, P_MOD_ON, "MOD"},
               {Kind::Pill, P_MOD_MODE, ""}});
    row(ry, {{Kind::Knob, P_MOD_RATE, "RATE"},
             {Kind::Knob, P_MOD_DEPTH, "DEPTH"},
             {Kind::Knob, P_MOD_FEEDBACK, "FDBK"}});
    row(ry, {{Kind::Knob, P_MOD_WIDTH, "WIDTH"},
             {Kind::Knob, P_MOD_MIX, "MIX"}});
  }
  // DELAY
  {
    double ry = section("DELAY", hFor(3, 1));
    strip(ry, {{Kind::Pill, P_DELAY_ON, "DELAY"},
               {Kind::Pill, P_DELAY_MODE, ""},
               {Kind::Pill, P_DELAY_SYNC, "SYNC"},
               {Kind::Pill, P_DELAY_DIV, ""}});
    row(ry, {{Kind::Knob, P_DELAY_TIME, "TIME"},
             {Kind::Knob, P_BPM, "BPM"},
             {Kind::Knob, P_DELAY_FEEDBACK, "FDBK"}});
    row(ry, {{Kind::Knob, P_DELAY_TONE, "TONE"},
             {Kind::Knob, P_DELAY_MOD, "MOD"},
             {Kind::Knob, P_DELAY_WIDTH, "WIDTH"}});
    row(ry, {{Kind::Knob, P_DELAY_DUCK, "DUCK"},
             {Kind::Knob, P_DELAY_MIX, "MIX"}});
  }
  // REVERB
  {
    double ry = section("REVERB", hFor(3, 1));
    strip(ry, {{Kind::Pill, P_REVERB_ON, "REVERB"},
               {Kind::Pill, P_REVERB_MODE, ""},
               {Kind::Pill, P_REVERB_FREEZE, "FREEZE"}});
    row(ry, {{Kind::Knob, P_REVERB_SIZE, "SIZE"},
             {Kind::Knob, P_REVERB_DECAY, "DECAY"},
             {Kind::Knob, P_REVERB_PREDELAY, "PRE"}});
    row(ry, {{Kind::Knob, P_REVERB_TONE, "TONE"},
             {Kind::Knob, P_REVERB_WIDTH, "WIDTH"},
             {Kind::Knob, P_REVERB_DUCK, "DUCK"}});
    row(ry, {{Kind::Knob, P_REVERB_MIX, "MIX"}});
  }
  // OUTPUT
  {
    double ry = section("OUTPUT", hFor(0, 1, true));
    const double faderW = cw * 0.55;
    L.cells.push_back(
        {Kind::Fader, P_OUTPUT, "OUT", cx, ry, faderW, L.faderH});
    const double mg = clampd(W * 0.015, 1.0, 3.0);
    L.meterRect = {cx + faderW + mg, ry, cw - faderW - mg, L.faderH};
    ry += L.faderH + L.rowGap;
    strip(ry, {{Kind::Pill, P_BYPASS, "BYPASS"}});
  }
  return L;
}

inline Layout buildListLayout(double W, double viewH) {
  Layout L;
  fillHeader(L, W, viewH);
  L.listMode = true;

  const double pad = L.pad;
  const double boxX = L.innerX;
  const double boxW = L.innerW;
  const double boxPad = clampd(W * 0.02, 1.0, 3.0);
  const double secHeadH = 12.0;
  const double rowGap = clampd(W * 0.015, 1.0, 2.0);
  const double sectionGap = clampd(W * 0.03, 2.0, 4.0);
  const double pillH = clampd(W * 0.24, 18.0, 24.0);
  const double baseRowH = clampd(W * 0.42, 28.0, 40.0);
  const double faderMin = clampd(W * 1.15, 72.0, 120.0);
  const double bodyTop = L.headY + L.headH + pad * 0.5;
  // 22 knob rows, 6 pill strips, 5 sections, 1 fader, 24 inner row gaps.
  const double fixed = 5.0 * secHeadH + 10.0 * boxPad + 6.0 * pillH +
                       24.0 * rowGap + 4.0 * sectionGap;
  const double baseNatural =
      bodyTop + fixed + 22.0 * baseRowH + faderMin + pad;
  const double H = std::max(viewH, baseNatural);
  const double extra = H - baseNatural;
  const double rowH =
      std::min(baseRowH + std::min(extra / 22.0,
                                   std::max(0.0, 46.0 - baseRowH)),
               46.0);
  const double usedByRows = 22.0 * (rowH - baseRowH);
  const double faderH = faderMin + std::max(0.0, extra - usedByRows);

  L.height = H;
  L.boxX = boxX;
  L.boxW = boxW;
  L.secHeadH = secHeadH;
  L.pillH = pillH;
  L.rowGap = rowGap;
  L.boxPad = boxPad;
  L.knobH = rowH;
  L.faderH = faderH;

  const double cx = boxX + boxPad;
  const double cw = boxW - 2.0 * boxPad;
  double y = bodyTop;
  auto section = [&](const char* title, double height) {
    Section s;
    s.title = title;
    s.x = boxX;
    s.y = y;
    s.w = boxW;
    s.h = height;
    L.sections.push_back(s);
    const double rowY = y + secHeadH + boxPad;
    y += height + sectionGap;
    return rowY;
  };
  auto hFor = [&](int knobRows, int strips, bool fader = false) {
    const int rows = knobRows + strips + (fader ? 1 : 0);
    return secHeadH + 2.0 * boxPad + knobRows * rowH + strips * pillH +
           (fader ? faderH : 0.0) +
           (rows > 0 ? (rows - 1) * rowGap : 0.0);
  };
  auto oneKnob = [&](double& ry, uint32_t param, const char* label) {
    addKnobRow(L, cx, cw, ry, rowH, rowGap, {{Kind::Knob, param, label}});
  };
  auto pills = [&](double& ry, std::initializer_list<RowItem> items) {
    addStrip(L, cx, cw, W, ry, pillH, rowGap, items);
  };

  // INPUT
  {
    double ry = section("INPUT", hFor(2, 0));
    oneKnob(ry, P_INPUT, "INPUT");
    oneKnob(ry, P_MIX, "MIX");
  }
  // MOD
  {
    double ry = section("MOD", hFor(5, 1));
    pills(ry, {{Kind::Pill, P_MOD_ON, "MOD"},
               {Kind::Pill, P_MOD_MODE, ""}});
    oneKnob(ry, P_MOD_RATE, "RATE");
    oneKnob(ry, P_MOD_DEPTH, "DEPTH");
    oneKnob(ry, P_MOD_FEEDBACK, "FDBK");
    oneKnob(ry, P_MOD_WIDTH, "WIDTH");
    oneKnob(ry, P_MOD_MIX, "MIX");
  }
  // DELAY
  {
    double ry = section("DELAY", hFor(8, 2));
    pills(ry, {{Kind::Pill, P_DELAY_ON, "DELAY"},
               {Kind::Pill, P_DELAY_MODE, ""}});
    pills(ry, {{Kind::Pill, P_DELAY_SYNC, "SYNC"},
               {Kind::Pill, P_DELAY_DIV, ""}});
    oneKnob(ry, P_DELAY_TIME, "TIME");
    oneKnob(ry, P_BPM, "BPM");
    oneKnob(ry, P_DELAY_FEEDBACK, "FDBK");
    oneKnob(ry, P_DELAY_TONE, "TONE");
    oneKnob(ry, P_DELAY_MOD, "MOD");
    oneKnob(ry, P_DELAY_WIDTH, "WIDTH");
    oneKnob(ry, P_DELAY_DUCK, "DUCK");
    oneKnob(ry, P_DELAY_MIX, "MIX");
  }
  // REVERB
  {
    double ry = section("REVERB", hFor(7, 2));
    pills(ry, {{Kind::Pill, P_REVERB_ON, "REVERB"},
               {Kind::Pill, P_REVERB_MODE, ""}});
    pills(ry, {{Kind::Pill, P_REVERB_FREEZE, "FREEZE"}});
    oneKnob(ry, P_REVERB_SIZE, "SIZE");
    oneKnob(ry, P_REVERB_DECAY, "DECAY");
    oneKnob(ry, P_REVERB_PREDELAY, "PRE");
    oneKnob(ry, P_REVERB_TONE, "TONE");
    oneKnob(ry, P_REVERB_WIDTH, "WIDTH");
    oneKnob(ry, P_REVERB_DUCK, "DUCK");
    oneKnob(ry, P_REVERB_MIX, "MIX");
  }
  // OUTPUT
  {
    double ry = section("OUTPUT", hFor(0, 1, true));
    const double faderW = cw * 0.62;
    L.cells.push_back(
        {Kind::Fader, P_OUTPUT, "OUT", cx, ry, faderW, faderH});
    const double mg = clampd(W * 0.015, 1.0, 3.0);
    L.meterRect = {cx + faderW + mg, ry, cw - faderW - mg, faderH};
    ry += faderH + rowGap;
    pills(ry, {{Kind::Pill, P_BYPASS, "BYPASS"}});
  }
  return L;
}

inline Layout buildLayout(double W, double viewH) {
  if (W < kListThreshold) return buildListLayout(W, viewH);
  return buildGridLayout(W, viewH);
}

inline bool scrollable(const Layout& L, double viewH) {
  return L.height > viewH + 0.5;
}

} // namespace embed
} // namespace space
