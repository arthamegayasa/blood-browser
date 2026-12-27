#include "ui.h"

namespace blood {
using A = Action;

int ScrollTrack::Thumb() const {
  if (visible >= total || height <= 0) return height;
  return std::clamp(MulDiv(height, visible, total), std::min(24, height), height);
}

int ScrollTrack::Position() const {
  if (visible >= total) return top;
  return top + MulDiv(height - Thumb(), offset, total - visible);
}

ScrollTrack Browser::Track(A action) {
  if (action == A::ScrollSettings) {
    int height = std::max(1, height_ - settings_.top);
    return {width_ - 10, settings_.top, height, settings_.contentHeight, height, settings_.offset};
  }
  if (action == A::ScrollPanel) {
    int top = top_ + (panel_ == Panel::Performance ? 58 : 106);
    return {width_ - 10, top, visibleRows_ * 56, static_cast<int>(rows_.size()), visibleRows_, panelOffset_};
  }
  return {left_ - 8,    strip_.start, visibleTabs_ * strip_.rowHeight, static_cast<int>(strip_.rows.size()),
          visibleTabs_, tabOffset_};
}

void Browser::PaintTrack(Controls& u, A action) {
  auto track = Track(action);
  if (track.total <= track.visible) return;
  bool hot = u.HitArea(track.x - 4, track.top, 8, track.height, action) || drag_.kind == action;
  int radius = hot ? 3 : 2;
  u.c.Box(track.x - radius, track.Position(), 2 * radius, track.Thumb(), radius, hot ? u.t.accent : u.t.muted,
          hot ? .9f : .56f);
}

void Browser::DragTrack(int y) {
  auto track = Track(drag_.kind);
  const int length = track.height - track.Thumb();
  if (length <= 0) return;
  const int position = std::clamp(y - track.top - drag_.value, 0, length);
  track.offset = MulDiv(position, track.total - track.visible, length);
  if (drag_.kind == A::ScrollSettings) settings_.keyboard = false;
  Redraw();
}
}  // namespace blood
