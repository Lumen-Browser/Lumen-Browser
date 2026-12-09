// Copyright 2026 Lumen Browser Authors.

#include "chrome/browser/ui/kestrel_shell/lumen_dynamic_theme_controller.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/kestrel_shell/lumen_private_space_service.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_coordinator.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_service.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/common/pref_names.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/paint_throbber.h"

namespace lumen {

namespace {

std::optional<SkColor> ExtractVibrantColorFromBitmap(const SkBitmap& bitmap) {
  if (bitmap.empty() || bitmap.width() == 0 || bitmap.height() == 0) {
    return std::nullopt;
  }

  std::unordered_map<uint32_t, double> bucket_scores;
  std::unordered_map<uint32_t, uint64_t> bucket_r, bucket_g, bucket_b,
      bucket_count;

  const int step_x = std::max(1, bitmap.width() / 24);
  const int step_y = std::max(1, bitmap.height() / 24);

  for (int y = 0; y < bitmap.height(); y += step_y) {
    for (int x = 0; x < bitmap.width(); x += step_x) {
      SkColor c = bitmap.getColor(x, y);
      if (SkColorGetA(c) < 128) {
        continue;
      }
      color_utils::HSL hsl;
      color_utils::SkColorToHSL(c, &hsl);
      // Skip near-white, near-black, and very desaturated grays.
      if (hsl.l < 0.12 || hsl.l > 0.90 || hsl.s < 0.18) {
        continue;
      }
      // Quantize into 4-bit-per-channel buckets.
      uint32_t key = ((SkColorGetR(c) >> 4) << 8) |
                     ((SkColorGetG(c) >> 4) << 4) | (SkColorGetB(c) >> 4);
      double weight = 1.0 + hsl.s * 3.0;
      bucket_scores[key] += weight;
      bucket_r[key] += SkColorGetR(c);
      bucket_g[key] += SkColorGetG(c);
      bucket_b[key] += SkColorGetB(c);
      bucket_count[key] += 1;
    }
  }

  if (bucket_scores.empty()) {
    return std::nullopt;
  }

  uint32_t best_key = 0;
  double best_score = -1.0;
  for (const auto& [key, score] : bucket_scores) {
    if (score > best_score) {
      best_score = score;
      best_key = key;
    }
  }

  uint64_t count = bucket_count[best_key];
  return SkColorSetARGB(255, static_cast<U8CPU>(bucket_r[best_key] / count),
                        static_cast<U8CPU>(bucket_g[best_key] / count),
                        static_cast<U8CPU>(bucket_b[best_key] / count));
}

}  // namespace

LumenDynamicThemeController::LumenDynamicThemeController(
    BrowserWindowInterface* browser)
    : browser_(browser) {
  if (!browser_ || !browser_->GetProfile()) {
    return;
  }
  if (TabStripModel* model = browser_->GetTabStripModel()) {
    model->AddObserver(this);
  }
  if (PrefService* prefs = browser_->GetProfile()->GetPrefs()) {
    pref_registrar_.Init(prefs);
    pref_registrar_.Add(
        prefs::kLumenDynamicTheme,
        base::BindRepeating(&LumenDynamicThemeController::OnPrefChanged,
                            base::Unretained(this)));
    pref_registrar_.Add(
        prefs::kLumenSubtleNoise,
        base::BindRepeating(&LumenDynamicThemeController::OnPrefChanged,
                            base::Unretained(this)));
    pref_registrar_.Add(
        prefs::kLumenSubtleNoiseIntensity,
        base::BindRepeating(&LumenDynamicThemeController::OnPrefChanged,
                            base::Unretained(this)));
    gfx::SetLumenSubtleNoise(
        prefs->GetBoolean(prefs::kLumenSubtleNoise),
        prefs->GetInteger(prefs::kLumenSubtleNoiseIntensity));
  }
  AttachToActiveTab();
  ApplyForActiveTab();
  LumenPrivateSpaceService::PreloadSites(browser_->GetProfile());
}

LumenDynamicThemeController::~LumenDynamicThemeController() {
  if (browser_ && browser_->GetTabStripModel()) {
    browser_->GetTabStripModel()->RemoveObserver(this);
  }
  Observe(nullptr);
}

void LumenDynamicThemeController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (selection.active_tab_changed()) {
    AttachToActiveTab();
    ApplyForActiveTab();
  }
}

void LumenDynamicThemeController::DidChangeThemeColor() {
  ApplyForActiveTab();
}

void LumenDynamicThemeController::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  if (navigation_handle && navigation_handle->IsInPrimaryMainFrame() &&
      navigation_handle->HasCommitted()) {
    ApplyForActiveTab();
  }
}

void LumenDynamicThemeController::DocumentOnLoadCompletedInPrimaryMainFrame() {
  ApplyForActiveTab();
}

void LumenDynamicThemeController::OnFaviconUpdated(
    favicon::FaviconDriver* favicon_driver,
    NotificationIconType notification_icon_type,
    const GURL& icon_url,
    bool icon_url_changed,
    const gfx::Image& image) {
  ApplyForActiveTab();
}

void LumenDynamicThemeController::OnPrefChanged() {
  if (browser_ && browser_->GetProfile()) {
    if (PrefService* prefs = browser_->GetProfile()->GetPrefs()) {
      gfx::SetLumenSubtleNoise(
          prefs->GetBoolean(prefs::kLumenSubtleNoise),
          prefs->GetInteger(prefs::kLumenSubtleNoiseIntensity));
      const bool dynamic_pref = prefs->GetBoolean(prefs::kLumenDynamicTheme);
      if (LumenSpacesCoordinator* spaces =
              LumenSpacesCoordinator::From(browser_)) {
        if (const LumenSpace* active = spaces->GetActiveSpace()) {
          if (active->theme.dynamic_theme_enabled != dynamic_pref) {
            if (LumenSpacesService* svc =
                    LumenSpacesService::GetForProfile(browser_->GetProfile())) {
              LumenSpaceTheme updated = active->theme;
              updated.dynamic_theme_enabled = dynamic_pref;
              svc->UpdateSpaceTheme(active->id, updated);
            }
          }
        }
      }
    }
  }
  ApplyForActiveTab();
  if (browser_) {
    if (BrowserView* bv = BrowserView::GetBrowserViewForBrowser(browser_)) {
      bv->SchedulePaint();
      if (bv->top_container()) {
        bv->top_container()->SchedulePaint();
      }
      if (bv->toolbar()) {
        bv->toolbar()->SchedulePaint();
        if (bv->toolbar()->location_bar_view()) {
          bv->toolbar()->location_bar_view()->SchedulePaint();
        }
      }
    }
  }
}

void LumenDynamicThemeController::AttachToActiveTab() {
  favicon_observation_.Reset();
  if (!browser_ || !browser_->GetTabStripModel()) {
    Observe(nullptr);
    return;
  }
  content::WebContents* active_wc =
      browser_->GetTabStripModel()->GetActiveWebContents();
  Observe(active_wc);
  if (active_wc) {
    if (auto* favicon_driver =
            favicon::ContentFaviconDriver::FromWebContents(active_wc)) {
      favicon_observation_.Observe(favicon_driver);
    }
  }
}

std::optional<SkColor> LumenDynamicThemeController::ExtractAccentColor(
    content::WebContents* wc) const {
  if (!wc) {
    return std::nullopt;
  }

  // 1. Prefer the page's explicit <meta name="theme-color"> if vibrant enough.
  if (std::optional<SkColor> meta_color = wc->GetThemeColor()) {
    if (SkColorGetA(*meta_color) >= 128) {
      return SkColorSetA(*meta_color, 255);
    }
  }

  // 2. Fallback: extract dominant vibrant color from the site's favicon.
  if (auto* favicon_driver =
          favicon::ContentFaviconDriver::FromWebContents(wc)) {
    gfx::Image favicon = favicon_driver->GetFavicon();
    if (!favicon.IsEmpty()) {
      if (auto vibrant = ExtractVibrantColorFromBitmap(favicon.AsBitmap())) {
        return vibrant;
      }
    }
  }

  return std::nullopt;
}

void LumenDynamicThemeController::ApplyForActiveTab() {
  if (!browser_ || !browser_->GetProfile()) {
    return;
  }
  Profile* profile = browser_->GetProfile();
  ThemeService* theme_service = ThemeServiceFactory::GetForProfile(profile);
  if (!theme_service) {
    return;
  }

  PrefService* prefs = profile->GetPrefs();
  bool enabled = prefs && prefs->GetBoolean(prefs::kLumenDynamicTheme);

  if (LumenSpacesCoordinator* spaces = LumenSpacesCoordinator::From(browser_)) {
    if (const LumenSpace* active = spaces->GetActiveSpace()) {
      enabled = active->theme.dynamic_theme_enabled;
      if (!enabled) {
        if (last_applied_color_ != active->theme.seed_color) {
          last_applied_color_ = active->theme.seed_color;
          theme_service->SetUserColor(active->theme.seed_color);
        }
        return;
      }
    }
  }

  std::optional<SkColor> target_color;
  if (enabled && browser_->GetTabStripModel()) {
    target_color =
        ExtractAccentColor(browser_->GetTabStripModel()->GetActiveWebContents());
  }

  if (target_color == last_applied_color_) {
    return;
  }
  last_applied_color_ = target_color;
  theme_service->SetUserColor(target_color);
}

}  // namespace lumen
