// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_adblock_tab_helper.h"

#include <algorithm>

#include "base/functional/callback_helpers.h"
#include "base/json/json_string_value_serializer.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_service.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"

namespace lumen {

namespace {

bool IsInternalScheme(const GURL& url) {
  return !url.SchemeIsHTTPOrHTTPS();
}

std::string JsonQuote(const std::string& s) {
  std::string out;
  JSONStringValueSerializer serializer(&out);
  serializer.Serialize(base::Value(s));
  return out;
}

}  // namespace

WEB_CONTENTS_USER_DATA_KEY_IMPL(LumenAdblockTabHelper);

LumenAdblockTabHelper::LumenAdblockTabHelper(content::WebContents* web_contents)
    : content::WebContentsObserver(web_contents),
      content::WebContentsUserData<LumenAdblockTabHelper>(*web_contents) {
  if (Profile* profile =
          Profile::FromBrowserContext(web_contents->GetBrowserContext())) {
    LumenAdblockService::GetForProfile(profile);
  }
}

LumenAdblockTabHelper::~LumenAdblockTabHelper() = default;

// static
void LumenAdblockTabHelper::RecordBlockedOnUI(
    content::FrameTreeNodeId frame_tree_node_id,
    const std::string& domain,
    AdblockCategory category) {
  content::WebContents* wc =
      content::WebContents::FromFrameTreeNodeId(frame_tree_node_id);
  if (!wc) {
    return;
  }
  if (auto* helper = FromWebContents(wc)) {
    helper->RecordBlocked(domain, category);
  }
  if (Profile* profile = Profile::FromBrowserContext(wc->GetBrowserContext())) {
    if (auto* service = LumenAdblockService::GetForProfile(profile)) {
      service->RecordBlocked(category);
    }
  }
}

// static
void LumenAdblockTabHelper::RecordParamStrippedOnUI(
    content::FrameTreeNodeId frame_tree_node_id) {
  content::WebContents* wc =
      content::WebContents::FromFrameTreeNodeId(frame_tree_node_id);
  if (!wc) {
    return;
  }
  if (auto* helper = FromWebContents(wc)) {
    helper->RecordParamStripped();
  }
  if (Profile* profile = Profile::FromBrowserContext(wc->GetBrowserContext())) {
    if (auto* service = LumenAdblockService::GetForProfile(profile)) {
      service->RecordParamStripped();
    }
  }
}

void LumenAdblockTabHelper::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void LumenAdblockTabHelper::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

void LumenAdblockTabHelper::RecordBlocked(const std::string& domain,
                                          AdblockCategory category) {
  if (category == AdblockCategory::kTracker) {
    ++trackers_blocked_;
  } else {
    ++ads_blocked_;
  }
  if (!domain.empty() && blocked_domains_.size() < 50) {
    auto it = std::ranges::find(blocked_domains_, domain,
                                &BlockedDomainEntry::domain);
    if (it == blocked_domains_.end()) {
      blocked_domains_.push_back({domain, category});
    }
  }
  NotifyObservers();
}

void LumenAdblockTabHelper::RecordParamStripped() {
  ++params_stripped_;
  NotifyObservers();
}

void LumenAdblockTabHelper::NotifyObservers() {
  for (Observer& obs : observers_) {
    obs.OnAdblockStatsChanged();
  }
}

void LumenAdblockTabHelper::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle->IsInPrimaryMainFrame() ||
      !navigation_handle->HasCommitted()) {
    return;
  }
  if (!navigation_handle->IsSameDocument()) {
    ads_blocked_ = 0;
    trackers_blocked_ = 0;
    params_stripped_ = 0;
    blocked_domains_.clear();
    NotifyObservers();
  }
  InjectCosmeticAndScriptlets(navigation_handle->GetRenderFrameHost());
}

void LumenAdblockTabHelper::DOMContentLoaded(
    content::RenderFrameHost* render_frame_host) {
  InjectCosmeticAndScriptlets(render_frame_host);
}

void LumenAdblockTabHelper::InjectCosmeticAndScriptlets(
    content::RenderFrameHost* render_frame_host) {
  if (!render_frame_host || !render_frame_host->IsInPrimaryMainFrame()) {
    return;
  }
  const GURL url = render_frame_host->GetLastCommittedURL();
  if (IsInternalScheme(url)) {
    return;
  }
  Profile* profile =
      Profile::FromBrowserContext(web_contents()->GetBrowserContext());
  LumenAdblockService* service = LumenAdblockService::GetForProfile(profile);
  if (!service) {
    return;
  }
  AdblockSnapshot snapshot = service->GetSnapshot();
  AdblockLevel level = snapshot.EffectiveLevelFor(url);
  if (level == AdblockLevel::kNoRestriction || !snapshot.engine) {
    return;
  }

  AdblockCosmeticResult cosmetic =
      snapshot.engine->GetCosmeticResources(url, level);

  // Inject cosmetic CSS in isolated world (bypasses page CSP).
  if (!cosmetic.css.empty()) {
    std::string js =
        "(function(){try{var s=document.getElementById('lumen-adblock-cosmetic');"
        "if(!s){s=document.createElement('style');s.id='lumen-adblock-cosmetic';"
        "(document.head||document.documentElement).appendChild(s);}"
        "s.textContent=" +
        JsonQuote(cosmetic.css) + ";}catch(e){}})();";
    render_frame_host->ExecuteJavaScriptInIsolatedWorld(
        base::UTF8ToUTF16(js), base::NullCallback(), /*world_id=*/1);
  }

  // Inject Brave/uBO scriptlets into page context.
  if (!cosmetic.script.empty()) {
    std::string wrapper =
        "(function(){try{var sc=document.createElement('script');"
        "sc.textContent=" +
        JsonQuote(cosmetic.script) +
        ";(document.head||document.documentElement).appendChild(sc);"
        "sc.remove();}catch(e){}})();";
    render_frame_host->ExecuteJavaScriptInIsolatedWorld(
        base::UTF8ToUTF16(wrapper), base::NullCallback(), /*world_id=*/1);
  }
}

}  // namespace lumen
