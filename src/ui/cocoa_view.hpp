// Space Suite - Cocoa view host
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <memory>

namespace space {

class Shared;
struct PanelState;
class Panel;

// Hosts the cairo Panel inside an NSView.  The panel draws straight from
// Shared/PanelState, so the view ticks it, repaints, and asks the host to
// process when parameter edits are pending.
class CocoaView {
public:
  CocoaView();
  ~CocoaView();
  CocoaView(const CocoaView&) = delete;
  CocoaView& operator=(const CocoaView&) = delete;

  void setContent(Panel* panel, Shared* shared, PanelState* state);
  void setFlushCallback(std::function<void()> callback);
  void attach(void* parentNsView);
  void detach();
  void resize(int width, int height);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace space
