// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_auto_pip_controller.h"

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_coordinator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/media_session.h"
#include "content/public/browser/web_contents.h"

namespace lumen {

LumenAutoPipController::LumenAutoPipController(BrowserWindowInterface* browser)
    : browser_(browser),
      tab_strip_model_(browser ? browser->GetTabStripModel() : nullptr) {
  if (tab_strip_model_) {
    tab_strip_model_->AddObserver(this);
  }
  pip_observation_.Observe(PictureInPictureWindowManager::GetInstance());
}

LumenAutoPipController::~LumenAutoPipController() {
  Shutdown();
}

void LumenAutoPipController::Shutdown() {
  if (is_shut_down_) {
    return;
  }
  is_shut_down_ = true;
  pip_observation_.Reset();
  if (tab_strip_model_) {
    tab_strip_model_->RemoveObserver(this);
    tab_strip_model_ = nullptr;
  }
  auto_pip_wc_.reset();
}

void LumenAutoPipController::OnExitPictureInPicture() {
  auto_pip_wc_.reset();
}

bool LumenAutoPipController::IsAutoPipEnabled() const {
  if (!browser_ || !browser_->GetProfile()) {
    return false;
  }
  PrefService* prefs = browser_->GetProfile()->GetPrefs();
  if (!prefs || !prefs->FindPreference(prefs::kLumenAutoPip)) {
    return false;
  }
  return prefs->GetBoolean(prefs::kLumenAutoPip);
}

void LumenAutoPipController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (is_shut_down_ || !selection.active_tab_changed() ||
      tab_strip_model->closing_all()) {
    return;
  }

  if (LumenSpacesCoordinator* spaces = LumenSpacesCoordinator::From(browser_)) {
    if (spaces->is_switching_spaces()) {
      return;
    }
  }

  PictureInPictureWindowManager* pip_manager =
      PictureInPictureWindowManager::GetInstance();

  // If the user switched back to the tab that triggered Auto-PiP, exit PiP
  // seamlessly.
  if (selection.new_contents && auto_pip_wc_ &&
      selection.new_contents == auto_pip_wc_.get() &&
      pip_manager->IsInPictureInPicture() &&
      pip_manager->GetWebContents() == selection.new_contents) {
    pip_manager->ExitPictureInPicture();
    auto_pip_wc_.reset();
    return;
  }

  if (!IsAutoPipEnabled()) {
    return;
  }

  content::WebContents* old_wc = selection.old_contents;
  if (!old_wc || old_wc->IsBeingDestroyed() ||
      old_wc->GetCurrentlyPlayingVideoCount() <= 0 ||
      pip_manager->IsInPictureInPicture()) {
    return;
  }

  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&LumenAutoPipController::TriggerAutoPip,
                     weak_factory_.GetWeakPtr(), old_wc->GetWeakPtr()));
}

void LumenAutoPipController::TriggerAutoPip(
    base::WeakPtr<content::WebContents> weak_wc) {
  if (is_shut_down_ || !IsAutoPipEnabled() || !tab_strip_model_) {
    return;
  }
  content::WebContents* wc = weak_wc.get();
  if (!wc || wc->IsBeingDestroyed() ||
      wc == tab_strip_model_->GetActiveWebContents() ||
      wc->GetCurrentlyPlayingVideoCount() <= 0) {
    return;
  }
  PictureInPictureWindowManager* pip_manager =
      PictureInPictureWindowManager::GetInstance();
  if (pip_manager->IsInPictureInPicture()) {
    return;
  }
  if (content::MediaSession* session = content::MediaSession::GetIfExists(wc)) {
    auto_pip_wc_ = wc->GetWeakPtr();
    session->EnterPictureInPicture();
  }
}

}  // namespace lumen
