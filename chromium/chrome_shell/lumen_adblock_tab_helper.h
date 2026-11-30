// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_TAB_HELPER_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_TAB_HELPER_H_

#include <string>
#include <vector>

#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_engine.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

namespace lumen {

struct BlockedDomainEntry {
  std::string domain;
  AdblockCategory category = AdblockCategory::kAd;
};

// Tracks per-tab adblock statistics and injects cosmetic CSS + scriptlets.
class LumenAdblockTabHelper
    : public content::WebContentsObserver,
      public content::WebContentsUserData<LumenAdblockTabHelper> {
 public:
  class Observer : public base::CheckedObserver {
   public:
    virtual void OnAdblockStatsChanged() = 0;
  };

  ~LumenAdblockTabHelper() override;

  static void RecordBlockedOnUI(content::FrameTreeNodeId frame_tree_node_id,
                                const std::string& domain,
                                AdblockCategory category);
  static void RecordParamStrippedOnUI(
      content::FrameTreeNodeId frame_tree_node_id);

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  int total_blocked() const { return ads_blocked_ + trackers_blocked_; }
  int ads_blocked() const { return ads_blocked_; }
  int trackers_blocked() const { return trackers_blocked_; }
  int params_stripped() const { return params_stripped_; }
  const std::vector<BlockedDomainEntry>& blocked_domains() const {
    return blocked_domains_;
  }

  // content::WebContentsObserver:
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;
  void DOMContentLoaded(content::RenderFrameHost* render_frame_host) override;

 private:
  friend class content::WebContentsUserData<LumenAdblockTabHelper>;

  explicit LumenAdblockTabHelper(content::WebContents* web_contents);

  void RecordBlocked(const std::string& domain, AdblockCategory category);
  void RecordParamStripped();
  void InjectCosmeticAndScriptlets(content::RenderFrameHost* render_frame_host);
  void NotifyObservers();

  int ads_blocked_ = 0;
  int trackers_blocked_ = 0;
  int params_stripped_ = 0;
  std::vector<BlockedDomainEntry> blocked_domains_;
  base::ObserverList<Observer> observers_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_TAB_HELPER_H_
