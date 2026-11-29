// Copyright 2026 Lumen Browser Authors.
// Dynamic Theme controller: adapts browser accent color to the active tab.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_DYNAMIC_THEME_CONTROLLER_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_DYNAMIC_THEME_CONTROLLER_H_

#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/favicon/core/favicon_driver.h"
#include "components/favicon/core/favicon_driver_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/web_contents_observer.h"
#include "third_party/skia/include/core/SkColor.h"

class BrowserWindowInterface;

namespace lumen {

class LumenDynamicThemeController : public TabStripModelObserver,
                                    public content::WebContentsObserver,
                                    public favicon::FaviconDriverObserver {
 public:
  explicit LumenDynamicThemeController(BrowserWindowInterface* browser);
  LumenDynamicThemeController(const LumenDynamicThemeController&) = delete;
  LumenDynamicThemeController& operator=(const LumenDynamicThemeController&) =
      delete;
  ~LumenDynamicThemeController() override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

  // content::WebContentsObserver:
  void DidChangeThemeColor() override;
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;
  void DocumentOnLoadCompletedInPrimaryMainFrame() override;

  // favicon::FaviconDriverObserver:
  void OnFaviconUpdated(favicon::FaviconDriver* favicon_driver,
                        NotificationIconType notification_icon_type,
                        const GURL& icon_url,
                        bool icon_url_changed,
                        const gfx::Image& image) override;

 private:
  void OnPrefChanged();
  void AttachToActiveTab();
  void ApplyForActiveTab();
  std::optional<SkColor> ExtractAccentColor(content::WebContents* wc) const;

  raw_ptr<BrowserWindowInterface> browser_;
  PrefChangeRegistrar pref_registrar_;
  base::ScopedObservation<favicon::FaviconDriver,
                          favicon::FaviconDriverObserver>
      favicon_observation_{this};
  std::optional<SkColor> last_applied_color_;
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_DYNAMIC_THEME_CONTROLLER_H_
