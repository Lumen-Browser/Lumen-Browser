// Copyright 2026 Kestrel Browser Authors.

#include "chrome/browser/ui/kestrel_shell/kestrel_tab_bridge.h"

#include <string>

#include "base/json/json_writer.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"

namespace kestrel {

KestrelTabBridge::KestrelTabBridge(BrowserWindowInterface* browser,
                                   content::WebContents* chrome_webview_wc)
    : browser_(browser), chrome_wc_(chrome_webview_wc) {
  if (browser_ && browser_->GetTabStripModel()) {
    browser_->GetTabStripModel()->AddObserver(this);
  }
}

KestrelTabBridge::~KestrelTabBridge() {
  if (browser_ && browser_->GetTabStripModel()) {
    browser_->GetTabStripModel()->RemoveObserver(this);
  }
}

void KestrelTabBridge::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (selection.active_tab_changed()) {
    Observe(selection.new_contents);
  }
  PushState();
}

void KestrelTabBridge::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  PushState();
}

void KestrelTabBridge::TitleWasSet(content::NavigationEntry* entry) {
  PushState();
}

void KestrelTabBridge::PushState() {
  if (!browser_ || !chrome_wc_) {
    return;
  }
  TabStripModel* model = browser_->GetTabStripModel();
  if (!model) {
    return;
  }

  base::ListValue tabs;
  const int active_index = model->active_index();
  for (int i = 0; i < model->count(); ++i) {
    content::WebContents* wc = model->GetWebContentsAt(i);
    base::DictValue t;
    t.Set("id", i + 1);
    t.Set("title", wc ? base::UTF16ToUTF8(wc->GetTitle()) : "New Tab");
    tabs.Append(std::move(t));
  }

  content::WebContents* active_wc = model->GetActiveWebContents();
  base::DictValue state;
  state.Set("active_tab", active_index >= 0 ? active_index + 1 : 0);
  state.Set("url", active_wc ? active_wc->GetLastCommittedURL().spec() : "");
  state.Set("can_go_back",
            active_wc ? active_wc->GetController().CanGoBack() : false);
  state.Set("can_go_forward",
            active_wc ? active_wc->GetController().CanGoForward() : false);
  state.Set("tabs", std::move(tabs));

  std::string json = base::WriteJson(state).value_or("{}");
  std::string js = "window.__kestrelChromeUpdate && window.__kestrelChromeUpdate(" +
                   json + ");";
  if (auto* rfh = chrome_wc_->GetPrimaryMainFrame()) {
    rfh->ExecuteJavaScriptForTests(base::UTF8ToUTF16(js), base::NullCallback(),
                                   /*world_id=*/0);
  }
}

}  // namespace kestrel
