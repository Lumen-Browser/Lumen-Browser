// Copyright 2026 Lumen Browser Authors.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SYNC_SERVICE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SYNC_SERVICE_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/supports_user_data.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "components/history/core/browser/history_types.h"

class Profile;

namespace network {
class SimpleURLLoader;
}

namespace kestrel {

// Per-profile service managing Lumen Self-Hosted Cloud Sync state,
// periodic server reachability checks, E2EE encryption, and sync cycles.
class LumenSyncService : public base::SupportsUserData::Data {
 public:
  class Observer : public base::CheckedObserver {
   public:
    virtual void OnSyncStateChanged() {}
  };

  static LumenSyncService* GetForProfile(Profile* profile);

  explicit LumenSyncService(Profile* profile);
  LumenSyncService(const LumenSyncService&) = delete;
  LumenSyncService& operator=(const LumenSyncService&) = delete;
  ~LumenSyncService() override;

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  bool IsConnected() const { return connected_; }
  bool IsServerReachable() const { return server_reachable_; }
  bool IsSyncing() const { return status_ == "syncing"; }
  const std::string& status() const { return status_; }
  const std::string& server_url() const { return server_url_; }
  const std::string& username() const { return username_; }
  const std::string& status_message() const { return status_message_; }
  const std::string& last_error() const { return last_error_; }

  base::DictValue BuildStatusDict() const;

  void TestConnection(const std::string& raw_url);
  void Login(const std::string& raw_url,
             const std::string& username,
             const std::string& password,
             const std::string& passphrase,
             const std::string& device_name,
             bool is_register);
  void TriggerSync();
  void SetToggle(const std::string& kind, bool enabled);
  void Disconnect();
  void CheckHealth();

 private:
  void OnHealthCheckComplete(std::unique_ptr<network::SimpleURLLoader> loader,
                             std::optional<std::string> response_body);
  void OnTestConnectionComplete(std::unique_ptr<network::SimpleURLLoader> loader,
                                std::optional<std::string> response_body);
  void OnAuthComplete(std::unique_ptr<network::SimpleURLLoader> loader,
                      std::string server_url,
                      std::string username,
                      std::string device_name,
                      std::string passphrase,
                      std::optional<std::string> response_body);
  void PullPage(int64_t since);
  void OnPullComplete(std::unique_ptr<network::SimpleURLLoader> loader,
                      std::optional<std::string> response_body);
  void ApplyPulledItems(const base::ListValue& items);
  void ApplyPulledBookmark(const base::DictValue& data, bool deleted);
  void FlushPendingBookmarks();
  void ApplyPulledPref(const base::DictValue& data, bool deleted);
  void ApplyPulledTheme(const base::DictValue& data, bool deleted);
  void ApplyPulledSpace(const base::DictValue& data, bool deleted);
  void ApplyPulledHistory(const base::DictValue& data, bool deleted);
  void OnSpacesRead(std::string spaces_json);
  void OnHistoryQueried(history::QueryResults results);
  void PushNextBatch();
  void OnPushBatchComplete(std::unique_ptr<network::SimpleURLLoader> loader,
                           size_t batch_count,
                           std::optional<std::string> response_body);

  void CollectAndPushAllData();
  bool IsKindEnabled(const std::string& kind) const;
  base::DictValue MakeEncryptedEnvelope(const std::string& kind,
                                        const std::string& natural_key,
                                        int64_t updated_at_us,
                                        const std::string& plaintext_json) const;

  void StartHealthTimerIfConnected();
  void LoadStateFromDisk();
  void SaveStateToDisk() const;
  void NotifyObservers();

  raw_ptr<Profile> profile_;
  base::FilePath state_path_;
  base::CancelableTaskTracker history_tracker_;
  base::RepeatingTimer health_timer_;
  base::ObserverList<Observer> observers_;

  bool connected_ = false;
  bool server_reachable_ = false;
  std::string status_ = "disconnected";  // disconnected | idle | syncing | offline
  std::string server_url_;
  std::string username_;
  std::string device_name_ = "Lumen Desktop";
  std::string user_id_;
  std::string device_id_;
  std::string token_;
  std::string salt_;
  std::string passphrase_;
  int64_t last_seq_ = 0;
  int synced_count_ = 0;
  std::string last_sync_time_;
  std::string status_message_;
  std::string last_error_;
  std::string test_message_;
  base::DictValue toggles_;

  std::vector<base::DictValue> push_queue_;
  std::vector<base::DictValue> pending_bookmarks_;
  size_t pulled_in_cycle_ = 0;
  size_t pushed_in_cycle_ = 0;

  base::WeakPtrFactory<LumenSyncService> weak_factory_{this};
};

}  // namespace kestrel

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SYNC_SERVICE_H_
