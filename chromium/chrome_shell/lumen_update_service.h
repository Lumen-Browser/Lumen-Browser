// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_UPDATE_SERVICE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_UPDATE_SERVICE_H_

#include <cstdint>
#include <memory>
#include <string>

#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/timer/timer.h"

class BrowserWindowInterface;

namespace network {
class SimpleURLLoader;
}  // namespace network

namespace lumen {

inline constexpr char kLumenVersion[] = "0.1.0";
inline constexpr char kLumenGitHubRepo[] = "Sidharth-Prabhu/Lumen-Browser";

enum class LumenUpdateStatus {
  kIdle,
  kChecking,
  kUpToDate,
  kUpdateAvailable,
  kError,
};

struct LumenUpdateInfo {
  LumenUpdateInfo();
  LumenUpdateInfo(const LumenUpdateInfo&);
  LumenUpdateInfo& operator=(const LumenUpdateInfo&);
  LumenUpdateInfo(LumenUpdateInfo&&);
  LumenUpdateInfo& operator=(LumenUpdateInfo&&);
  ~LumenUpdateInfo();

  LumenUpdateStatus status = LumenUpdateStatus::kIdle;
  std::string current_version = kLumenVersion;
  std::string latest_version;
  std::string release_name;
  std::string release_notes;
  std::string release_url;
  std::string download_url;
  std::string asset_name;
  int64_t asset_size_bytes = 0;
  std::string error_message;
};

// Process-wide GitHub Releases update checker for Lumen Browser.
class LumenUpdateService {
 public:
  class Observer : public base::CheckedObserver {
   public:
    virtual void OnLumenUpdateStateChanged(const LumenUpdateInfo& info) = 0;
  };

  static LumenUpdateService* GetInstance();

  LumenUpdateService();
  LumenUpdateService(const LumenUpdateService&) = delete;
  LumenUpdateService& operator=(const LumenUpdateService&) = delete;
  ~LumenUpdateService();

  // Starts the initial startup check and 6-hour periodic check (idempotent).
  void EnsureStarted();

  // Triggers an immediate GitHub Releases check.
  void CheckForUpdates(bool user_initiated);

  // Downloads the matching OS release asset if available, or opens the GitHub
  // release page in a new tab.
  void DownloadOrOpenUpdate(BrowserWindowInterface* browser);

  const LumenUpdateInfo& info() const { return info_; }

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

 private:
  void OnFetchComplete(bool user_initiated, std::optional<std::string> body);
  void NotifyObservers();

  LumenUpdateInfo info_;
  bool started_ = false;
  base::OneShotTimer startup_timer_;
  base::RepeatingTimer periodic_timer_;
  std::unique_ptr<network::SimpleURLLoader> url_loader_;
  base::ObserverList<Observer> observers_;
  base::WeakPtrFactory<LumenUpdateService> weak_factory_{this};
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_UPDATE_SERVICE_H_
