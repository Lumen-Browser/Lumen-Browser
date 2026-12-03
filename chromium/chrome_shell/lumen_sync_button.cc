// Copyright 2026 Lumen Browser Authors.

#include "chrome/browser/ui/kestrel_shell/lumen_sync_button.h"

#include <string>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/highlight_path_generator.h"

namespace kestrel {

namespace {
constexpr int kButtonSize = 28;
constexpr SkColor kGreenDotColor = SkColorSetRGB(0x34, 0xA8, 0x53);
constexpr SkColor kRedDotColor = SkColorSetRGB(0xEA, 0x43, 0x35);
constexpr SkColor kSyncingDotColor = SkColorSetRGB(0xFB, 0xBC, 0x04);
}  // namespace

LumenSyncButton::LumenSyncButton(Profile* profile)
    : views::Button(base::BindRepeating(&LumenSyncButton::OnPressed,
                                        base::Unretained(this))),
      profile_(profile),
      service_(LumenSyncService::GetForProfile(profile)) {
  SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
  views::InstallCircleHighlightPathGenerator(this);
  GetViewAccessibility().SetName(u"Lumen Sync");

  if (service_) {
    observation_.Observe(service_);
  }
  UpdateFromService();
}

LumenSyncButton::~LumenSyncButton() = default;

gfx::Size LumenSyncButton::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(kButtonSize, kButtonSize);
}

void LumenSyncButton::OnThemeChanged() {
  views::Button::OnThemeChanged();
  SchedulePaint();
}

void LumenSyncButton::OnSyncStateChanged() {
  UpdateFromService();
}

void LumenSyncButton::OnPressed() {
  if (service_) {
    service_->TriggerSync();
  }
}

void LumenSyncButton::UpdateFromService() {
  if (!service_ || !service_->IsConnected()) {
    SetVisible(false);
    return;
  }

  SetVisible(true);
  std::string tip = "Lumen Sync (" + service_->username() + ")\n";
  if (service_->IsSyncing()) {
    tip += service_->status_message().empty() ? "Syncing..."
                                              : service_->status_message();
  } else if (service_->IsServerReachable()) {
    tip += "Server reachable";
    if (!service_->status_message().empty()) {
      tip += " • " + service_->status_message();
    }
    tip += "\nClick to sync now";
  } else {
    tip += "Server unreachable";
    if (!service_->last_error().empty()) {
      tip += " (" + service_->last_error() + ")";
    }
    tip += "\nClick to retry sync";
  }
  SetTooltipText(base::UTF8ToUTF16(tip));
  SchedulePaint();
}

void LumenSyncButton::PaintButtonContents(gfx::Canvas* canvas) {
  const gfx::Rect bounds = GetContentsBounds();
  const float cx = bounds.CenterPoint().x();
  const float cy = bounds.CenterPoint().y();

  const auto* cp = GetColorProvider();
  SkColor fg = cp ? cp->GetColor(kColorTabForegroundActiveFrameActive)
                  : SK_ColorWHITE;
  SkColor bg_ring = cp ? cp->GetColor(kColorTabBackgroundInactiveFrameActive)
                       : SkColorSetRGB(0x20, 0x21, 0x24);

  // Subtle hover/pressed pill background
  if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
    cc::PaintFlags bg_flags;
    bg_flags.setAntiAlias(true);
    bg_flags.setColor(SkColorSetA(fg, GetState() == STATE_PRESSED ? 40 : 24));
    canvas->DrawCircle(gfx::PointF(cx, cy), 13.0f, bg_flags);
  }

  // Draw clean sync arrows icon (two curved arcs + arrowheads)
  cc::PaintFlags stroke;
  stroke.setAntiAlias(true);
  stroke.setStyle(cc::PaintFlags::kStroke_Style);
  stroke.setStrokeWidth(1.6f);
  stroke.setStrokeCap(cc::PaintFlags::kRound_Cap);
  stroke.setStrokeJoin(cc::PaintFlags::kRound_Join);
  stroke.setColor(fg);

  const float r = 5.5f;
  // Top arc (left to right)
  SkPathBuilder top_arc;
  top_arc.moveTo(cx - r, cy - 0.8f);
  top_arc.cubicTo(cx - r * 0.6f, cy - r * 1.15f, cx + r * 0.6f,
                  cy - r * 1.15f, cx + r, cy - 0.8f);
  // Arrowhead on top-right
  top_arc.lineTo(cx + r - 2.6f, cy - 0.8f);
  top_arc.moveTo(cx + r, cy - 0.8f);
  top_arc.lineTo(cx + r, cy - 3.4f);
  canvas->DrawPath(top_arc.detach(), stroke);

  // Bottom arc (right to left)
  SkPathBuilder bot_arc;
  bot_arc.moveTo(cx + r, cy + 0.8f);
  bot_arc.cubicTo(cx + r * 0.6f, cy + r * 1.15f, cx - r * 0.6f,
                  cy + r * 1.15f, cx - r, cy + 0.8f);
  // Arrowhead on bottom-left
  bot_arc.lineTo(cx - r + 2.6f, cy + 0.8f);
  bot_arc.moveTo(cx - r, cy + 0.8f);
  bot_arc.lineTo(cx - r, cy + 3.4f);
  canvas->DrawPath(bot_arc.detach(), stroke);

  // Draw reachability indicator dot in bottom-right corner
  if (service_ && service_->IsConnected()) {
    SkColor dot_color = service_->IsSyncing()
                            ? kSyncingDotColor
                            : (service_->IsServerReachable() ? kGreenDotColor
                                                             : kRedDotColor);
    const gfx::PointF dot_center(cx + 6.5f, cy + 6.5f);

    cc::PaintFlags ring_flags;
    ring_flags.setAntiAlias(true);
    ring_flags.setColor(bg_ring);
    canvas->DrawCircle(dot_center, 4.2f, ring_flags);

    cc::PaintFlags dot_flags;
    dot_flags.setAntiAlias(true);
    dot_flags.setColor(dot_color);
    canvas->DrawCircle(dot_center, 2.8f, dot_flags);
  }
}

BEGIN_METADATA(LumenSyncButton)
END_METADATA

}  // namespace kestrel
