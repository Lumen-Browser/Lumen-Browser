// Copyright 2026 Kestrel Browser Authors.
// Pushes `Browser*` / `TabStripModel*` state to `chrome://kestrel-chrome`.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_TAB_BRIDGE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_TAB_BRIDGE_H_

#include "base/memory/raw_ptr.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "content/public/browser/web_contents_observer.h"

class BrowserWindowInterface;

namespace content {
class WebContents;
}

namespace kestrel {

class KestrelTabBridge : public TabStripModelObserver,
                         public content::WebContentsObserver {
 public:
  KestrelTabBridge(BrowserWindowInterface* browser, content::WebContents* chrome_webview_wc);
  KestrelTabBridge(const KestrelTabBridge&) = delete;
  KestrelTabBridge& operator=(const KestrelTabBridge&) = delete;
  ~KestrelTabBridge() override;

  void PushState();

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

  // content::WebContentsObserver:
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;
  void TitleWasSet(content::NavigationEntry* entry) override;

 private:
  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<content::WebContents> chrome_wc_;
};

}  // namespace kestrel

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_TAB_BRIDGE_H_
