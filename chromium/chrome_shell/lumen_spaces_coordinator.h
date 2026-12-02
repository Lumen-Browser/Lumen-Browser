// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_COORDINATOR_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_COORDINATOR_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/containers/flat_map.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_service.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_types.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/tabs/public/tab_interface.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

namespace views {
class ViewTracker;
}  // namespace views

class BrowserWindowInterface;
class ExpandOnHoverLock;
class TabStripModel;

namespace content {
class WebContents;
}

namespace lumen {

// Per-window coordinator that connects a normal browser window's TabStripModel
// to the profile's LumenSpacesService. Handles snapshotting tabs/groups,
// switching between spaces without closing the window, restoring the last
// active space on startup, and moving tabs between spaces.
class LumenSpacesCoordinator : public TabStripModelObserver,
                               public LumenSpacesService::Observer {
 public:
  class Observer : public base::CheckedObserver {
   public:
    virtual void OnActiveSpaceChanged(const LumenSpace& space) {}
    virtual void OnSpacesListChanged() {}
  };

  DECLARE_USER_DATA(LumenSpacesCoordinator);

  explicit LumenSpacesCoordinator(BrowserWindowInterface* browser);
  LumenSpacesCoordinator(const LumenSpacesCoordinator&) = delete;
  LumenSpacesCoordinator& operator=(const LumenSpacesCoordinator&) = delete;
  ~LumenSpacesCoordinator() override;

  static LumenSpacesCoordinator* From(BrowserWindowInterface* browser);

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  const std::string& active_space_id() const { return active_space_id_; }
  const LumenSpace* GetActiveSpace() const;
  LumenSpacesService* service() const { return service_; }
  bool is_switching_spaces() const { return is_switching_spaces_; }

  // Switches the window's TabStripModel to |space_id|, snapshotting the
  // outgoing space first.
  bool SwitchToSpace(const std::string& space_id);
  bool SwitchToNextSpace();
  bool SwitchToPreviousSpace();

  // Prompts for lock authentication if |space_id| is locked, then invokes
  // |on_authenticated| on success (or immediately if unlocked).
  void AuthenticateForSpaceAction(const std::string& space_id,
                                  base::OnceClosure on_authenticated);

  // Creates a new space and immediately switches to it.
  const LumenSpace* CreateAndSwitchToSpace(const std::u16string& name,
                                           const std::u16string& emoji = u"");

  // Moves |tab_handle| from the current space into |target_space_id| and closes
  // it from the current TabStripModel (opening a New Tab if it was the last
  // tab).
  bool MoveTabToSpace(tabs::TabHandle tab_handle,
                      const std::string& target_space_id);

  // Deletes |space_id|. If it is the active space, switches to another space
  // first. Returns false if |space_id| is the last remaining space.
  bool DeleteSpace(const std::string& space_id);

  // Updates and immediately applies the active space's theme or settings.
  bool UpdateActiveSpaceTheme(const LumenSpaceTheme& theme);
  bool UpdateActiveSpaceSettings(const LumenSpaceSettings& settings);

  // Immediately snapshots the current tabs into the active space and flushes
  // LumenSpacesService to disk.
  void FlushNow();

  // Tears down observers and flushes state before window destruction.
  void Shutdown();

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabChanged(tabs::TabHandle tab, TabChangeType change_type) override;
  void OnTabPinnedStateChanged(tabs::TabHandle tab) override;
  void OnTabGroupChanged(const TabGroupChange& change) override;

  // LumenSpacesService::Observer:
  void OnSpacesChanged() override;
  void OnSpaceUpdated(const std::string& space_id) override;

 private:
  struct LiveSpaceTab {
    LiveSpaceTab();
    LiveSpaceTab(LiveSpaceTab&&);
    LiveSpaceTab& operator=(LiveSpaceTab&&);
    ~LiveSpaceTab();

    std::unique_ptr<content::WebContents> contents;
    bool is_pinned = false;
    std::optional<std::string> group_id;
  };

  struct LiveSpaceState {
    LiveSpaceState();
    LiveSpaceState(LiveSpaceState&&);
    LiveSpaceState& operator=(LiveSpaceState&&);
    ~LiveSpaceState();

    std::vector<LiveSpaceTab> tabs;
    std::vector<LumenSpaceTabGroup> groups;
    int active_tab_index = 0;
  };

  void RestoreInitialSpaceIfNeeded();
  void SwapToSpaceTabs(const std::string& outgoing_space_id,
                       const LumenSpace& incoming_space);
  void ApplySpaceTheme(const LumenSpace& space);
  void ApplySpaceSettings(const LumenSpace& space, bool unmute_if_disabled);
  void ApplySettingsToWebContents(content::WebContents* contents,
                                  const LumenSpaceSettings& settings,
                                  bool unmute_if_disabled);
  void SnapshotCurrentTabs();
  void ScheduleSnapshot();
  void OnBrowserDidClose(BrowserWindowInterface* browser);
  void TriggerWaveTransition(SkColor accent_color, bool forward);
  void ClearWaveTransition();
  bool PerformSwitchToSpace(const std::string& space_id);
  bool PerformMoveTabToSpace(tabs::TabHandle tab_handle,
                             const std::string& target_space_id);
  bool PerformDeleteSpace(const std::string& space_id);
  void OnSpaceAuthenticated(uint64_t generation,
                            base::OnceClosure on_authenticated,
                            bool success);

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<TabStripModel> tab_strip_model_;
  raw_ptr<LumenSpacesService> service_;

  std::string active_space_id_;
  base::flat_map<std::string, LiveSpaceState> live_spaces_;
  bool is_switching_spaces_ = false;
  uint64_t auth_generation_ = 0;
  bool has_restored_initial_space_ = false;
  bool is_shut_down_ = false;

  base::OneShotTimer snapshot_timer_;
  std::unique_ptr<views::ViewTracker> wave_tracker_;
  std::unique_ptr<ExpandOnHoverLock> auth_sidebar_lock_;
  base::CallbackListSubscription browser_close_subscription_;
  base::ObserverList<Observer> observers_;
  ui::ScopedUnownedUserData<LumenSpacesCoordinator> scoped_unowned_user_data_;
  base::WeakPtrFactory<LumenSpacesCoordinator> weak_factory_{this};
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_COORDINATOR_H_
