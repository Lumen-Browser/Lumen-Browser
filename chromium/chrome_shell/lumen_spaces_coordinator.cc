// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_spaces_coordinator.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/auto_reset.h"
#include "base/containers/flat_map.h"
#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_service.h"
#include "chrome/browser/ui/kestrel_shell/lumen_space_auth.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/common/pref_names.h"
#include "chrome/common/webui_url_constants.h"
#include "components/prefs/pref_service.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/zoom/zoom_controller.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/linear_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/paint_throbber.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_tracker.h"
#include "url/gurl.h"

namespace lumen {

namespace {

constexpr base::TimeDelta kSnapshotDebounce = base::Milliseconds(250);
constexpr base::TimeDelta kWaveTransitionDuration = base::Milliseconds(420);

// Non-blocking overlay view that creates a sonic-boom transition from the
// Spaces section: a soft expanding radial shockwave paired with a slight
// zoom-out -> zoom-in -> settle pulse on the content area.
class SpaceWaveTransitionView : public views::View,
                                public gfx::AnimationDelegate {
  METADATA_HEADER(SpaceWaveTransitionView, views::View)

 public:
  SpaceWaveTransitionView(SkColor accent_color,
                          bool forward,
                          views::View* pulse_target)
      : accent_color_(accent_color),
        forward_(forward),
        pulse_target_tracker_(pulse_target),
        animation_(kWaveTransitionDuration,
                   gfx::LinearAnimation::kDefaultFrameRate,
                   this) {
    SetProperty(views::kViewIgnoredByLayoutKey, true);
    SetCanProcessEventsWithinSubtree(false);
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    if (pulse_target && !pulse_target->layer()) {
      pulse_target->SetPaintToLayer();
    }
    animation_.Start();
  }
  SpaceWaveTransitionView(const SpaceWaveTransitionView&) = delete;
  SpaceWaveTransitionView& operator=(const SpaceWaveTransitionView&) = delete;
  ~SpaceWaveTransitionView() override {
    animation_.Stop();
    ResetPulseTarget();
  }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override {
    ApplySonicZoomPulse(animation_.GetCurrentValue());
    SchedulePaint();
  }

  void AnimationEnded(const gfx::Animation* animation) override {
    ResetPulseTarget();
    if (parent()) {
      parent()->RemoveChildViewT(this);
    }
  }

  void AnimationCanceled(const gfx::Animation* animation) override {
    ResetPulseTarget();
    if (parent()) {
      parent()->RemoveChildViewT(this);
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const float w = static_cast<float>(width());
    const float h = static_cast<float>(height());
    if (w <= 0.0f || h <= 0.0f) {
      return;
    }

    const double raw = animation_.GetCurrentValue();
    const double t =
        gfx::Tween::CalculateValue(gfx::Tween::FAST_OUT_SLOW_IN, raw);

    double envelope = 1.0;
    if (raw < 0.12) {
      envelope = raw / 0.12;
    } else if (raw > 0.38) {
      envelope = std::max(0.0, (1.0 - raw) / 0.62);
    }
    if (envelope <= 0.0) {
      return;
    }

    // Radiate slantedly from the Spaces section (bottom-left sidebar).
    const float origin_x = std::min(72.0f, w * 0.12f);
    const float origin_y = std::max(0.0f, h - 76.0f);
    const float max_dist = std::hypot(w - origin_x, origin_y) * 1.15f;
    const float r = static_cast<float>(t) * max_dist;
    const float band_width = std::clamp(w * 0.22f, 150.0f, 300.0f);
    const float inner_r = std::max(0.0f, r - band_width);

    canvas->Save();
    canvas->sk_canvas()->translate(origin_x, origin_y);
    canvas->sk_canvas()->rotate(forward_ ? -28.0f : -22.0f);

    const float rx = std::max(1.0f, r * 1.20f);
    const float ry = std::max(1.0f, r * 0.85f);
    const SkRect outer_rect = SkRect::MakeLTRB(-rx, -ry, rx, ry);

    // Soft Gaussian-like shockwave band (no hard line).
    const float inner_stop = std::clamp(inner_r / rx, 0.0f, 0.85f);
    const float mid_stop = inner_stop + (1.0f - inner_stop) * 0.55f;
    const SkColor4f colors[4] = {
        SkColor4f::FromColor(SkColorSetA(accent_color_, 0)),
        SkColor4f::FromColor(SkColorSetA(
            accent_color_, static_cast<uint8_t>(56 * envelope))),
        SkColor4f::FromColor(SkColorSetA(
            accent_color_, static_cast<uint8_t>(78 * envelope))),
        SkColor4f::FromColor(SkColorSetA(accent_color_, 0)),
    };
    const SkScalar pos[4] = {inner_stop, mid_stop, 0.92f, 1.0f};

    cc::PaintFlags fill_flags;
    fill_flags.setAntiAlias(true);
    fill_flags.setStyle(cc::PaintFlags::kFill_Style);
    fill_flags.setShader(cc::PaintShader::MakeRadialGradient(
        SkPoint::Make(0.0f, 0.0f), rx, colors, pos, 4, SkTileMode::kClamp));
    canvas->sk_canvas()->drawOval(outer_rect, fill_flags);

    canvas->Restore();
  }

 private:
  void ApplySonicZoomPulse(double raw) {
    views::View* target = pulse_target_tracker_.view();
    if (!target || !target->layer()) {
      return;
    }

    // Sonic boom scale curve:
    // 0.00 -> 0.30: compress slightly (1.000 -> 0.984)
    // 0.30 -> 0.65: rebound zoom-out/expand (0.984 -> 1.012)
    // 0.65 -> 1.00: settle smoothly back to 1.000
    float scale = 1.0f;
    float opacity = 1.0f;
    if (raw < 0.30) {
      const double u = gfx::Tween::CalculateValue(gfx::Tween::EASE_OUT,
                                                  raw / 0.30);
      scale = 1.0f - 0.016f * static_cast<float>(u);
      opacity = 1.0f - 0.08f * static_cast<float>(u);
    } else if (raw < 0.65) {
      const double u = gfx::Tween::CalculateValue(
          gfx::Tween::EASE_IN_OUT, (raw - 0.30) / 0.35);
      scale = 0.984f + 0.028f * static_cast<float>(u);
      opacity = 0.92f + 0.08f * static_cast<float>(u);
    } else {
      const double u = gfx::Tween::CalculateValue(
          gfx::Tween::EASE_OUT, (raw - 0.65) / 0.35);
      scale = 1.012f - 0.012f * static_cast<float>(u);
      opacity = 1.0f;
    }

    const gfx::Size sz = target->size();
    gfx::Transform transform;
    if (!sz.IsEmpty()) {
      transform.Translate(sz.width() * 0.5f, sz.height() * 0.5f);
      transform.Scale(scale, scale);
      transform.Translate(-sz.width() * 0.5f, -sz.height() * 0.5f);
    }
    target->layer()->SetTransform(transform);
    target->layer()->SetOpacity(opacity);
  }

  void ResetPulseTarget() {
    if (views::View* target = pulse_target_tracker_.view();
        target && target->layer()) {
      target->layer()->SetTransform(gfx::Transform());
      target->layer()->SetOpacity(1.0f);
    }
  }

  SkColor accent_color_;
  bool forward_;
  views::ViewTracker pulse_target_tracker_;
  gfx::LinearAnimation animation_;
};

BEGIN_METADATA(SpaceWaveTransitionView)
END_METADATA

bool IsBlankOrNewTabUrl(const GURL& url) {
  if (!url.is_valid() || url.is_empty()) {
    return true;
  }
  return url == GURL(chrome::kChromeUINewTabURL) || url == GURL("about:blank");
}

LumenSpaceTab SnapshotSingleTab(TabStripModel* model, int index) {
  LumenSpaceTab tab;
  content::WebContents* contents = model->GetWebContentsAt(index);
  if (contents) {
    const GURL& url = contents->GetLastCommittedURL().is_valid()
                          ? contents->GetLastCommittedURL()
                          : contents->GetVisibleURL();
    tab.url = url.is_valid() ? url.spec() : chrome::kChromeUINewTabURL;
    tab.title = contents->GetTitle();
  } else {
    tab.url = chrome::kChromeUINewTabURL;
  }
  tab.is_pinned = model->IsTabPinned(index);
  tab.is_active = (index == model->active_index());
  if (std::optional<tab_groups::TabGroupId> group_id =
          model->GetTabGroupForTab(index)) {
    tab.group_id = group_id->ToString();
  }
  return tab;
}

}  // namespace

DEFINE_USER_DATA(LumenSpacesCoordinator);

LumenSpacesCoordinator::LiveSpaceTab::LiveSpaceTab() = default;
LumenSpacesCoordinator::LiveSpaceTab::LiveSpaceTab(LiveSpaceTab&&) = default;
LumenSpacesCoordinator::LiveSpaceTab&
LumenSpacesCoordinator::LiveSpaceTab::operator=(LiveSpaceTab&&) = default;
LumenSpacesCoordinator::LiveSpaceTab::~LiveSpaceTab() = default;

LumenSpacesCoordinator::LiveSpaceState::LiveSpaceState() = default;
LumenSpacesCoordinator::LiveSpaceState::LiveSpaceState(LiveSpaceState&&) =
    default;
LumenSpacesCoordinator::LiveSpaceState&
LumenSpacesCoordinator::LiveSpaceState::operator=(LiveSpaceState&&) = default;
LumenSpacesCoordinator::LiveSpaceState::~LiveSpaceState() = default;

LumenSpacesCoordinator::LumenSpacesCoordinator(BrowserWindowInterface* browser)
    : browser_(browser),
      tab_strip_model_(browser->GetTabStripModel()),
      service_(LumenSpacesService::GetForProfile(browser->GetProfile())),
      scoped_unowned_user_data_(browser->GetUnownedUserDataHost(), *this) {
  CHECK(tab_strip_model_);
  CHECK(service_);

  // Pick initial active space from service.
  if (!service_->last_active_space_id().empty() &&
      service_->GetSpaceById(service_->last_active_space_id())) {
    active_space_id_ = service_->last_active_space_id();
  } else if (const LumenSpace* def = service_->GetDefaultSpace()) {
    active_space_id_ = def->id;
  }

  tab_strip_model_->AddObserver(this);
  service_->AddObserver(this);
  browser_close_subscription_ = browser_->RegisterBrowserDidClose(
      base::BindRepeating(&LumenSpacesCoordinator::OnBrowserDidClose,
                          weak_factory_.GetWeakPtr()));

  // Restore saved tabs after initial startup tab creation settles.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&LumenSpacesCoordinator::RestoreInitialSpaceIfNeeded,
                     weak_factory_.GetWeakPtr()));
}

LumenSpacesCoordinator::~LumenSpacesCoordinator() {
  Shutdown();
}

// static
LumenSpacesCoordinator* LumenSpacesCoordinator::From(
    BrowserWindowInterface* browser) {
  return browser ? Get(browser->GetUnownedUserDataHost()) : nullptr;
}

void LumenSpacesCoordinator::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void LumenSpacesCoordinator::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

const LumenSpace* LumenSpacesCoordinator::GetActiveSpace() const {
  return service_ ? service_->GetSpaceById(active_space_id_) : nullptr;
}

void LumenSpacesCoordinator::AuthenticateForSpaceAction(
    const std::string& space_id,
    base::OnceClosure on_authenticated) {
  if (is_shut_down_ || !service_) {
    return;
  }
  const LumenSpace* space = service_->GetSpaceById(space_id);
  if (!space) {
    return;
  }
  if (space->lock_mode == LumenSpaceLockMode::kNone) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, std::move(on_authenticated));
    return;
  }
  const uint64_t gen = ++auth_generation_;
  if (BrowserView* bv =
          browser_ ? BrowserView::GetBrowserViewForBrowser(browser_) : nullptr;
      bv && bv->tab_strip_view()) {
    auth_sidebar_lock_ = bv->tab_strip_view()->GetExpandOnHoverLock(
        ExpandOnHoverLockType::kKeepExpanded);
  }
  if (space->lock_mode == LumenSpaceLockMode::kDeviceAuth ||
      space->lock_mode == LumenSpaceLockMode::kCustomPassword) {
    ShowSpaceLockScreen(
        browser_, *space,
        base::BindOnce(&LumenSpacesCoordinator::OnSpaceAuthenticated,
                       weak_factory_.GetWeakPtr(), gen,
                       std::move(on_authenticated)));
  }
}

bool LumenSpacesCoordinator::SwitchToSpace(const std::string& space_id) {
  if (is_shut_down_ || is_switching_spaces_) {
    return false;
  }
  if (space_id == active_space_id_) {
    ++auth_generation_;
    DismissSpaceLockScreen(browser_);
    auth_sidebar_lock_.reset();
    return false;
  }

  const LumenSpace* target_ptr = service_->GetSpaceById(space_id);
  if (!target_ptr) {
    return false;
  }

  if (target_ptr->lock_mode != LumenSpaceLockMode::kNone) {
    if (!has_restored_initial_space_) {
      // On browser launch, temporarily show the default unlocked space so the
      // locked space's tabs stay hidden, then prompt once the window is shown.
      if (const LumenSpace* def = service_->GetDefaultSpace();
          def && def->id != space_id &&
          def->lock_mode == LumenSpaceLockMode::kNone) {
        PerformSwitchToSpace(def->id);
      }
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(
              &LumenSpacesCoordinator::AuthenticateForSpaceAction,
              weak_factory_.GetWeakPtr(), space_id,
              base::BindOnce(
                  base::IgnoreResult(
                      &LumenSpacesCoordinator::PerformSwitchToSpace),
                  weak_factory_.GetWeakPtr(), space_id)),
          base::Milliseconds(350));
      return false;
    }
    AuthenticateForSpaceAction(
        space_id,
        base::BindOnce(
            base::IgnoreResult(&LumenSpacesCoordinator::PerformSwitchToSpace),
            weak_factory_.GetWeakPtr(), space_id));
    return false;
  }

  return PerformSwitchToSpace(space_id);
}

void LumenSpacesCoordinator::OnSpaceAuthenticated(
    uint64_t generation,
    base::OnceClosure on_authenticated,
    bool success) {
  if (generation != auth_generation_) {
    return;
  }
  if (success && !is_shut_down_ && on_authenticated) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<LumenSpacesCoordinator> self, uint64_t gen,
               base::OnceClosure cb) {
              if (cb) {
                std::move(cb).Run();
              }
              if (self && self->auth_generation_ == gen) {
                self->auth_sidebar_lock_.reset();
              }
            },
            weak_factory_.GetWeakPtr(), generation,
            std::move(on_authenticated)));
    return;
  }
  auth_sidebar_lock_.reset();
}

bool LumenSpacesCoordinator::PerformSwitchToSpace(const std::string& space_id) {
  if (is_shut_down_ || is_switching_spaces_ || space_id == active_space_id_) {
    return false;
  }
  ++auth_generation_;
  DismissSpaceLockScreen(browser_);
  auth_sidebar_lock_.reset();

  const LumenSpace* target_ptr = service_->GetSpaceById(space_id);
  if (!target_ptr) {
    return false;
  }

  LumenSpace target_copy = *target_ptr;
  const std::string outgoing_id = active_space_id_;
  const bool should_animate_wave = has_restored_initial_space_;

  bool wave_forward = true;
  if (should_animate_wave && service_) {
    const auto& spaces = service_->spaces();
    size_t out_idx = 0;
    size_t in_idx = 0;
    for (size_t i = 0; i < spaces.size(); ++i) {
      if (spaces[i].id == outgoing_id) {
        out_idx = i;
      }
      if (spaces[i].id == target_copy.id) {
        in_idx = i;
      }
    }
    wave_forward = in_idx >= out_idx;
  }

  // Cancel any pending debounced snapshot and immediately snapshot outgoing.
  snapshot_timer_.Stop();
  if (has_restored_initial_space_) {
    SnapshotCurrentTabs();
  }
  has_restored_initial_space_ = true;

  SwapToSpaceTabs(outgoing_id, target_copy);

  active_space_id_ = target_copy.id;
  service_->SetLastActiveSpaceId(active_space_id_);

  if (const LumenSpace* active = GetActiveSpace()) {
    ApplySpaceTheme(*active);
    ApplySpaceSettings(*active, /*unmute_if_disabled=*/false);
    for (Observer& observer : observers_) {
      observer.OnActiveSpaceChanged(*active);
    }
    if (should_animate_wave) {
      const SkColor accent =
          active->theme.seed_color.value_or(SkColorSetRGB(0x5c, 0x7c, 0xfa));
      TriggerWaveTransition(accent, wave_forward);
    }
  }
  return true;
}

bool LumenSpacesCoordinator::SwitchToNextSpace() {
  if (is_shut_down_ || !service_ || service_->spaces().size() <= 1) {
    return false;
  }
  const auto& spaces = service_->spaces();
  for (size_t i = 0; i < spaces.size(); ++i) {
    if (spaces[i].id == active_space_id_) {
      return SwitchToSpace(spaces[(i + 1) % spaces.size()].id);
    }
  }
  return false;
}

bool LumenSpacesCoordinator::SwitchToPreviousSpace() {
  if (is_shut_down_ || !service_ || service_->spaces().size() <= 1) {
    return false;
  }
  const auto& spaces = service_->spaces();
  for (size_t i = 0; i < spaces.size(); ++i) {
    if (spaces[i].id == active_space_id_) {
      const size_t prev = (i == 0) ? (spaces.size() - 1) : (i - 1);
      return SwitchToSpace(spaces[prev].id);
    }
  }
  return false;
}

const LumenSpace* LumenSpacesCoordinator::CreateAndSwitchToSpace(
    const std::u16string& name,
    const std::u16string& emoji) {
  if (is_shut_down_) {
    return nullptr;
  }
  const LumenSpace& created = service_->CreateSpace(name, emoji);
  const std::string created_id = created.id;
  SwitchToSpace(created_id);
  return service_->GetSpaceById(created_id);
}

bool LumenSpacesCoordinator::MoveTabToSpace(tabs::TabHandle tab_handle,
                                            const std::string& target_space_id) {
  if (is_shut_down_ || is_switching_spaces_ ||
      target_space_id == active_space_id_) {
    return false;
  }
  const LumenSpace* target_ptr = service_->GetSpaceById(target_space_id);
  if (!target_ptr) {
    return false;
  }
  if (target_ptr->lock_mode != LumenSpaceLockMode::kNone) {
    AuthenticateForSpaceAction(
        target_space_id,
        base::BindOnce(
            base::IgnoreResult(&LumenSpacesCoordinator::PerformMoveTabToSpace),
            weak_factory_.GetWeakPtr(), tab_handle, target_space_id));
    return false;
  }
  return PerformMoveTabToSpace(tab_handle, target_space_id);
}

bool LumenSpacesCoordinator::PerformMoveTabToSpace(
    tabs::TabHandle tab_handle,
    const std::string& target_space_id) {
  if (is_shut_down_ || is_switching_spaces_ ||
      target_space_id == active_space_id_) {
    return false;
  }

  const LumenSpace* target_ptr = service_->GetSpaceById(target_space_id);
  if (!target_ptr) {
    return false;
  }

  int index = tab_strip_model_->GetIndexOfTab(tab_handle);
  if (index == TabStripModel::kNoTab) {
    return false;
  }

  LumenSpaceTab moved_tab = SnapshotSingleTab(tab_strip_model_, index);
  moved_tab.is_active = false;
  moved_tab.group_id.reset();

  LumenSpace target_copy = *target_ptr;
  if (!target_copy.is_default) {
    target_copy.tabs.push_back(moved_tab);
    service_->UpdateSpaceTabs(target_copy.id, std::move(target_copy.tabs),
                              std::move(target_copy.groups),
                              target_copy.active_tab_index);
  }

  // Prevent closing the window if this was the last tab in the current space.
  {
    base::AutoReset<bool> switching_guard(&is_switching_spaces_, true);
    const bool is_pinned = tab_strip_model_->IsTabPinned(index);
    if (tab_strip_model_->count() == 1) {
      chrome::AddAndReturnTabAt(browser_, GURL(chrome::kChromeUINewTabURL),
                                /*index=*/1, /*foreground=*/true);
      index = tab_strip_model_->GetIndexOfTab(tab_handle);
    }

    auto live_it = live_spaces_.find(target_space_id);
    if (live_it != live_spaces_.end() && index != TabStripModel::kNoTab) {
      // Target space is already live in memory: move the detached WebContents
      // directly so it never reloads.
      if (std::unique_ptr<content::WebContents> detached =
              tab_strip_model_->DetachWebContentsForInsertion(tab_handle)) {
        detached->WasHidden();
        LiveSpaceTab live_tab;
        live_tab.contents = std::move(detached);
        live_tab.is_pinned = is_pinned;
        live_it->second.tabs.push_back(std::move(live_tab));
      }
    } else if (index != TabStripModel::kNoTab) {
      tab_strip_model_->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
    }
  }

  ScheduleSnapshot();
  return true;
}

bool LumenSpacesCoordinator::DeleteSpace(const std::string& space_id) {
  if (is_shut_down_ || service_->spaces().size() <= 1) {
    return false;
  }
  const LumenSpace* space = service_->GetSpaceById(space_id);
  if (!space) {
    return false;
  }
  if (space->lock_mode != LumenSpaceLockMode::kNone) {
    AuthenticateForSpaceAction(
        space_id,
        base::BindOnce(
            base::IgnoreResult(&LumenSpacesCoordinator::PerformDeleteSpace),
            weak_factory_.GetWeakPtr(), space_id));
    return false;
  }
  return PerformDeleteSpace(space_id);
}

bool LumenSpacesCoordinator::PerformDeleteSpace(const std::string& space_id) {
  if (is_shut_down_ || service_->spaces().size() <= 1) {
    return false;
  }
  if (!service_->GetSpaceById(space_id)) {
    return false;
  }

  if (space_id == active_space_id_) {
    // Switch to another space first (prefer default, otherwise first other).
    std::string fallback_id;
    if (const LumenSpace* def = service_->GetDefaultSpace();
        def && def->id != space_id) {
      fallback_id = def->id;
    } else {
      for (const LumenSpace& space : service_->spaces()) {
        if (space.id != space_id) {
          fallback_id = space.id;
          break;
        }
      }
    }
    if (fallback_id.empty() || !SwitchToSpace(fallback_id)) {
      return false;
    }
  }

  live_spaces_.erase(space_id);
  return service_->DeleteSpace(space_id);
}

bool LumenSpacesCoordinator::UpdateActiveSpaceTheme(
    const LumenSpaceTheme& theme) {
  if (is_shut_down_ || !service_ || active_space_id_.empty()) {
    return false;
  }
  if (!service_->UpdateSpaceTheme(active_space_id_, theme)) {
    return false;
  }
  if (const LumenSpace* active = GetActiveSpace()) {
    ApplySpaceTheme(*active);
  }
  return true;
}

bool LumenSpacesCoordinator::UpdateActiveSpaceSettings(
    const LumenSpaceSettings& settings) {
  if (is_shut_down_ || !service_ || active_space_id_.empty()) {
    return false;
  }
  const LumenSpace* prev = GetActiveSpace();
  const bool was_muted = prev ? prev->settings.mute_all_tabs : false;
  if (!service_->UpdateSpaceSettings(active_space_id_, settings)) {
    return false;
  }
  if (const LumenSpace* active = GetActiveSpace()) {
    ApplySpaceSettings(*active, /*unmute_if_disabled=*/was_muted &&
                                    !settings.mute_all_tabs);
  }
  return true;
}

void LumenSpacesCoordinator::FlushNow() {
  if (is_shut_down_) {
    return;
  }
  snapshot_timer_.Stop();
  if (has_restored_initial_space_ && !is_switching_spaces_ &&
      tab_strip_model_ && tab_strip_model_->count() > 0) {
    SnapshotCurrentTabs();
  }
  live_spaces_.clear();
  if (service_) {
    service_->FlushNow();
  }
}

void LumenSpacesCoordinator::Shutdown() {
  if (is_shut_down_) {
    return;
  }
  auth_sidebar_lock_.reset();
  DismissSpaceLockScreen(browser_);
  ClearWaveTransition();
  snapshot_timer_.Stop();
  if (has_restored_initial_space_ && !is_switching_spaces_ &&
      tab_strip_model_ && tab_strip_model_->count() > 0) {
    SnapshotCurrentTabs();
  }
  live_spaces_.clear();
  if (service_) {
    service_->FlushNow();
    service_->RemoveObserver(this);
  }
  if (tab_strip_model_) {
    tab_strip_model_->RemoveObserver(this);
  }
  is_shut_down_ = true;
}

void LumenSpacesCoordinator::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (is_shut_down_ || is_switching_spaces_ || !has_restored_initial_space_) {
    return;
  }
  if (change.type() == TabStripModelChange::kInserted) {
    if (const LumenSpace* active = GetActiveSpace()) {
      for (const auto& contents_with_index : change.GetInsert()->contents) {
        ApplySettingsToWebContents(contents_with_index.contents,
                                   active->settings,
                                   /*unmute_if_disabled=*/false);
      }
    }
  }
  ScheduleSnapshot();
}

void LumenSpacesCoordinator::OnTabChanged(tabs::TabHandle tab,
                                          TabChangeType change_type) {
  if (is_shut_down_ || is_switching_spaces_ || !has_restored_initial_space_) {
    return;
  }
  if (const LumenSpace* active = GetActiveSpace()) {
    if (tabs::TabInterface* tab_iface = tab.Get()) {
      ApplySettingsToWebContents(tab_iface->GetContents(), active->settings,
                                 /*unmute_if_disabled=*/false);
    }
  }
  ScheduleSnapshot();
}

void LumenSpacesCoordinator::OnTabPinnedStateChanged(tabs::TabHandle tab) {
  if (is_shut_down_ || is_switching_spaces_ || !has_restored_initial_space_) {
    return;
  }
  ScheduleSnapshot();
}

void LumenSpacesCoordinator::OnTabGroupChanged(const TabGroupChange& change) {
  if (is_shut_down_ || is_switching_spaces_ || !has_restored_initial_space_) {
    return;
  }
  ScheduleSnapshot();
}

void LumenSpacesCoordinator::OnSpacesChanged() {
  if (!is_shut_down_ && service_ && !active_space_id_.empty() &&
      !service_->GetSpaceById(active_space_id_)) {
    if (const LumenSpace* fallback = service_->GetDefaultSpace()) {
      active_space_id_.clear();
      SwitchToSpace(fallback->id);
    }
  }
  for (Observer& observer : observers_) {
    observer.OnSpacesListChanged();
  }
}

void LumenSpacesCoordinator::OnSpaceUpdated(const std::string& space_id) {
  if (space_id == active_space_id_) {
    if (const LumenSpace* active = GetActiveSpace()) {
      ApplySpaceTheme(*active);
      ApplySpaceSettings(*active, /*unmute_if_disabled=*/false);
      for (Observer& observer : observers_) {
        observer.OnActiveSpaceChanged(*active);
      }
    }
  }
}

void LumenSpacesCoordinator::RestoreInitialSpaceIfNeeded() {
  if (is_shut_down_ || has_restored_initial_space_) {
    return;
  }
  has_restored_initial_space_ = true;

  const LumenSpace* active_ptr = GetActiveSpace();
  if (!active_ptr) {
    return;
  }

  // Default space follows Chromium's built-in startup preferences (New Tab /
  // Continue where you left off / Open specific pages), so only restore saved
  // space tabs when starting in a non-default space.
  bool should_restore = false;
  if (!active_ptr->is_default && !active_ptr->tabs.empty()) {
    if (tab_strip_model_->count() == 0) {
      should_restore = true;
    } else if (tab_strip_model_->count() == 1) {
      content::WebContents* wc = tab_strip_model_->GetWebContentsAt(0);
      const GURL& url = wc ? (wc->GetLastCommittedURL().is_valid()
                                  ? wc->GetLastCommittedURL()
                                  : wc->GetVisibleURL())
                           : GURL();
      if (IsBlankOrNewTabUrl(url) && !tab_strip_model_->IsTabPinned(0)) {
        should_restore = true;
      }
    }
  }

  if (should_restore) {
    LumenSpace space_copy = *active_ptr;
    SwapToSpaceTabs(/*outgoing_space_id=*/std::string(), space_copy);
  } else if (!active_ptr->is_default && tab_strip_model_->count() > 0) {
    SnapshotCurrentTabs();
  }

  service_->SetLastActiveSpaceId(active_space_id_);
  if (const LumenSpace* active = GetActiveSpace()) {
    ApplySpaceTheme(*active);
    ApplySpaceSettings(*active, /*unmute_if_disabled=*/false);
    for (Observer& observer : observers_) {
      observer.OnActiveSpaceChanged(*active);
    }
  }
}

void LumenSpacesCoordinator::SwapToSpaceTabs(
    const std::string& outgoing_space_id,
    const LumenSpace& incoming_space) {
  base::AutoReset<bool> switching_guard(&is_switching_spaces_, true);

  // 1. Snapshot outgoing live tabs & groups so we can detach them after
  //    inserting the incoming space's tabs (keeping the strip non-empty).
  struct OutgoingTabSpec {
    tabs::TabHandle handle;
    bool is_pinned = false;
    std::optional<std::string> group_id;
  };
  std::vector<OutgoingTabSpec> outgoing_specs;
  std::vector<LumenSpaceTabGroup> outgoing_groups;
  int outgoing_active_index = std::max(0, tab_strip_model_->active_index());

  TabGroupModel* group_model = tab_strip_model_->group_model();
  base::flat_map<std::string, bool> seen_outgoing_groups;
  for (int i = 0; i < tab_strip_model_->count(); ++i) {
    tabs::TabInterface* tab = tab_strip_model_->GetTabAtIndex(i);
    if (!tab) {
      continue;
    }
    OutgoingTabSpec spec;
    spec.handle = tab->GetHandle();
    spec.is_pinned = tab_strip_model_->IsTabPinned(i);
    if (std::optional<tab_groups::TabGroupId> gid =
            tab_strip_model_->GetTabGroupForTab(i)) {
      spec.group_id = gid->ToString();
      if (group_model && !seen_outgoing_groups.contains(*spec.group_id)) {
        if (const TabGroup* group = group_model->GetTabGroup(*gid)) {
          if (const tab_groups::TabGroupVisualData* vd = group->visual_data()) {
            LumenSpaceTabGroup g;
            g.id = *spec.group_id;
            g.title = vd->title();
            g.emoji = vd->emoji();
            g.color = vd->color();
            g.is_collapsed = vd->is_collapsed();
            outgoing_groups.push_back(std::move(g));
            seen_outgoing_groups[*spec.group_id] = true;
          }
        }
      }
    }
    outgoing_specs.push_back(std::move(spec));
  }

  // 2. Insert incoming space's tabs: reuse live TabModels if already in memory,
  //    otherwise create them once from the saved snapshot (or a New Tab).
  base::flat_map<std::string, std::vector<tabs::TabHandle>> group_tabs;
  std::vector<LumenSpaceTabGroup> incoming_groups;
  int target_active_index = incoming_space.active_tab_index;

  auto live_it = live_spaces_.find(incoming_space.id);
  if (live_it != live_spaces_.end() && !live_it->second.tabs.empty()) {
    LiveSpaceState live = std::move(live_it->second);
    live_spaces_.erase(live_it);
    incoming_groups = std::move(live.groups);
    target_active_index = live.active_tab_index;

    for (LiveSpaceTab& item : live.tabs) {
      if (!item.contents) {
        continue;
      }
      content::WebContents* raw_wc = item.contents.get();
      const int add_types =
          item.is_pinned ? AddTabTypes::ADD_PINNED : AddTabTypes::ADD_NONE;
      tab_strip_model_->InsertWebContentsAt(tab_strip_model_->count(),
                                            std::move(item.contents), add_types);
      if (item.group_id.has_value() && !item.is_pinned) {
        if (tabs::TabInterface* tab =
                tab_strip_model_->GetTabForWebContents(raw_wc)) {
          group_tabs[*item.group_id].push_back(tab->GetHandle());
        }
      }
    }
  } else {
    if (live_it != live_spaces_.end()) {
      live_spaces_.erase(live_it);
    }
    incoming_groups = incoming_space.groups;
    if (incoming_space.tabs.empty()) {
      chrome::AddAndReturnTabAt(browser_, GURL(chrome::kChromeUINewTabURL),
                                /*index=*/-1, /*foreground=*/true);
      target_active_index = 0;
    } else {
      auto insert_one = [&](const LumenSpaceTab& tab_spec) {
        GURL url(tab_spec.url);
        if (!url.is_valid()) {
          url = GURL(chrome::kChromeUINewTabURL);
        }
        content::WebContents* wc = chrome::AddAndReturnTabAt(
            browser_, url, /*index=*/-1, /*foreground=*/false, std::nullopt,
            tab_spec.is_pinned);
        if (wc) {
          if (tabs::TabInterface* tab =
                  tab_strip_model_->GetTabForWebContents(wc)) {
            tabs::TabHandle handle = tab->GetHandle();
            if (tab_spec.group_id.has_value() && !tab_spec.is_pinned) {
              group_tabs[*tab_spec.group_id].push_back(handle);
            }
          }
        }
      };

      for (const LumenSpaceTab& tab_spec : incoming_space.tabs) {
        if (tab_spec.is_pinned) {
          insert_one(tab_spec);
        }
      }
      for (const LumenSpaceTab& tab_spec : incoming_space.tabs) {
        if (!tab_spec.is_pinned) {
          insert_one(tab_spec);
        }
      }
    }
  }

  // 3. Detach (or close on initial startup restore) outgoing tabs.
  if (!outgoing_space_id.empty()) {
    LiveSpaceState outgoing_live;
    outgoing_live.groups = std::move(outgoing_groups);
    outgoing_live.active_tab_index = outgoing_active_index;
    for (const OutgoingTabSpec& spec : outgoing_specs) {
      if (std::unique_ptr<content::WebContents> detached =
              tab_strip_model_->DetachWebContentsForInsertion(spec.handle)) {
        detached->WasHidden();
        LiveSpaceTab live_tab;
        live_tab.contents = std::move(detached);
        live_tab.is_pinned = spec.is_pinned;
        live_tab.group_id = spec.group_id;
        outgoing_live.tabs.push_back(std::move(live_tab));
      }
    }
    if (!outgoing_live.tabs.empty()) {
      live_spaces_[outgoing_space_id] = std::move(outgoing_live);
    }
  } else {
    for (const OutgoingTabSpec& spec : outgoing_specs) {
      int idx = tab_strip_model_->GetIndexOfTab(spec.handle);
      if (idx != TabStripModel::kNoTab) {
        tab_strip_model_->CloseWebContentsAt(idx, TabCloseTypes::CLOSE_NONE);
      }
    }
  }

  // 4. Recreate incoming tab groups and apply their visual data.
  if (tab_strip_model_->SupportsTabGroups()) {
    for (const LumenSpaceTabGroup& group_spec : incoming_groups) {
      auto it = group_tabs.find(group_spec.id);
      if (it == group_tabs.end() || it->second.empty()) {
        continue;
      }
      std::vector<int> indices;
      for (tabs::TabHandle handle : it->second) {
        int idx = tab_strip_model_->GetIndexOfTab(handle);
        if (idx != TabStripModel::kNoTab) {
          indices.push_back(idx);
        }
      }
      if (indices.empty()) {
        continue;
      }
      std::sort(indices.begin(), indices.end());
      tab_groups::TabGroupId new_group = tab_strip_model_->AddToNewGroup(indices);
      tab_strip_model_->ChangeTabGroupVisuals(
          new_group, tab_groups::TabGroupVisualData(
                         group_spec.title, group_spec.color,
                         group_spec.is_collapsed, group_spec.emoji));
    }
  }

  // 5. Activate the saved/live active tab index.
  if (tab_strip_model_->count() > 0) {
    int clamped =
        std::clamp(target_active_index, 0, tab_strip_model_->count() - 1);
    tab_strip_model_->ActivateTabAt(
        clamped,
        TabStripUserGestureDetails(
            TabStripUserGestureDetails::GestureType::kOther));
  }
}

void LumenSpacesCoordinator::ApplySpaceTheme(const LumenSpace& space) {
  if (is_shut_down_ || !browser_ || !browser_->GetProfile()) {
    return;
  }
  Profile* profile = browser_->GetProfile();

  if (PrefService* prefs = profile->GetPrefs()) {
    if (prefs->FindPreference(prefs::kLumenDynamicTheme)) {
      prefs->SetBoolean(prefs::kLumenDynamicTheme,
                        space.theme.dynamic_theme_enabled);
    }
    if (prefs->FindPreference(prefs::kLumenSubtleNoise)) {
      prefs->SetBoolean(prefs::kLumenSubtleNoise, space.theme.noise_enabled);
    }
    const int intensity =
        prefs->FindPreference(prefs::kLumenSubtleNoiseIntensity)
            ? prefs->GetInteger(prefs::kLumenSubtleNoiseIntensity)
            : 35;
    gfx::SetLumenSubtleNoise(space.theme.noise_enabled, intensity);
  }

  if (ThemeService* theme_service =
          ThemeServiceFactory::GetForProfile(profile)) {
    ThemeService::BrowserColorScheme scheme =
        ThemeService::BrowserColorScheme::kSystem;
    switch (space.theme.color_scheme) {
      case LumenSpaceTheme::ColorScheme::kSystem:
        scheme = ThemeService::BrowserColorScheme::kSystem;
        break;
      case LumenSpaceTheme::ColorScheme::kLight:
        scheme = ThemeService::BrowserColorScheme::kLight;
        break;
      case LumenSpaceTheme::ColorScheme::kDark:
        scheme = ThemeService::BrowserColorScheme::kDark;
        break;
    }
    theme_service->SetBrowserColorScheme(scheme);

    if (!space.theme.dynamic_theme_enabled) {
      theme_service->SetUserColor(space.theme.seed_color);
    }
  }
}

void LumenSpacesCoordinator::ApplySpaceSettings(const LumenSpace& space,
                                                bool unmute_if_disabled) {
  if (is_shut_down_ || !browser_ || !browser_->GetProfile()) {
    return;
  }
  if (LumenAdblockService* adblock =
          LumenAdblockService::GetForProfile(browser_->GetProfile())) {
    adblock->SetSpaceShieldsEnabled(space.settings.shields_enabled);
  }
  if (tab_strip_model_) {
    for (int i = 0; i < tab_strip_model_->count(); ++i) {
      ApplySettingsToWebContents(tab_strip_model_->GetWebContentsAt(i),
                                 space.settings, unmute_if_disabled);
    }
  }
}

void LumenSpacesCoordinator::ApplySettingsToWebContents(
    content::WebContents* contents,
    const LumenSpaceSettings& settings,
    bool unmute_if_disabled) {
  if (!contents) {
    return;
  }
  if (settings.mute_all_tabs) {
    contents->SetAudioMuted(true);
  } else if (unmute_if_disabled) {
    contents->SetAudioMuted(false);
  }

  if (settings.default_zoom_level != 0.0) {
    if (zoom::ZoomController* zoom_controller =
            zoom::ZoomController::FromWebContents(contents)) {
      if (zoom_controller->GetZoomLevel() ==
          zoom_controller->GetDefaultZoomLevel()) {
        zoom_controller->SetZoomLevel(settings.default_zoom_level);
      }
    }
  }
}

void LumenSpacesCoordinator::SnapshotCurrentTabs() {
  if (is_shut_down_ || !service_ || !tab_strip_model_ ||
      active_space_id_.empty() || tab_strip_model_->count() == 0) {
    return;
  }
  const LumenSpace* active = GetActiveSpace();
  if (!active || active->is_default) {
    return;
  }

  std::vector<LumenSpaceTab> tabs;
  std::vector<LumenSpaceTabGroup> groups;
  base::flat_map<std::string, bool> seen_groups;

  const int count = tab_strip_model_->count();
  tabs.reserve(count);

  TabGroupModel* group_model = tab_strip_model_->group_model();

  for (int i = 0; i < count; ++i) {
    LumenSpaceTab tab = SnapshotSingleTab(tab_strip_model_, i);
    if (tab.group_id.has_value() && group_model &&
        !seen_groups.contains(*tab.group_id)) {
      if (std::optional<tab_groups::TabGroupId> gid =
              tab_strip_model_->GetTabGroupForTab(i)) {
        if (const TabGroup* group = group_model->GetTabGroup(*gid)) {
          const tab_groups::TabGroupVisualData* vd = group->visual_data();
          if (vd) {
            LumenSpaceTabGroup group_spec;
            group_spec.id = *tab.group_id;
            group_spec.title = vd->title();
            group_spec.emoji = vd->emoji();
            group_spec.color = vd->color();
            group_spec.is_collapsed = vd->is_collapsed();
            groups.push_back(std::move(group_spec));
            seen_groups[*tab.group_id] = true;
          }
        }
      }
    }
    tabs.push_back(std::move(tab));
  }

  int active_index = std::max(0, tab_strip_model_->active_index());
  service_->UpdateSpaceTabs(active_space_id_, std::move(tabs),
                            std::move(groups), active_index);
}

void LumenSpacesCoordinator::ScheduleSnapshot() {
  snapshot_timer_.Start(
      FROM_HERE, kSnapshotDebounce,
      base::BindOnce(&LumenSpacesCoordinator::SnapshotCurrentTabs,
                     weak_factory_.GetWeakPtr()));
}

void LumenSpacesCoordinator::TriggerWaveTransition(SkColor accent_color,
                                                   bool forward) {
  if (is_shut_down_ || !browser_ ||
      !gfx::Animation::ShouldRenderRichAnimation()) {
    return;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser_);
  if (!browser_view || browser_view->GetLocalBounds().IsEmpty()) {
    return;
  }
  ClearWaveTransition();
  auto wave_view = std::make_unique<SpaceWaveTransitionView>(
      accent_color, forward, browser_view->contents_container());
  wave_view->SetBoundsRect(browser_view->GetLocalBounds());
  views::View* raw_wave = browser_view->AddChildView(std::move(wave_view));
  wave_tracker_ = std::make_unique<views::ViewTracker>(raw_wave);
}

void LumenSpacesCoordinator::ClearWaveTransition() {
  if (!wave_tracker_) {
    return;
  }
  views::View* raw_wave = wave_tracker_->view();
  wave_tracker_.reset();
  if (raw_wave && raw_wave->parent()) {
    raw_wave->parent()->RemoveChildViewT(raw_wave);
  }
}

void LumenSpacesCoordinator::OnBrowserDidClose(
    BrowserWindowInterface* browser) {
  Shutdown();
}

}  // namespace lumen
