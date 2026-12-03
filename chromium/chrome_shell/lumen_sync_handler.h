// Copyright 2026 Lumen Browser Authors.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SYNC_HANDLER_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SYNC_HANDLER_H_

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "chrome/browser/ui/kestrel_shell/lumen_sync_service.h"
#include "content/public/browser/web_ui_message_handler.h"

class Profile;

namespace kestrel {

// WebUI message handler for Lumen's Self-Hosted Cloud Sync inside
// chrome://settings ("You and Lumen"). Delegates to LumenSyncService.
class LumenSyncHandler : public content::WebUIMessageHandler,
                         public LumenSyncService::Observer {
 public:
  explicit LumenSyncHandler(Profile* profile);
  LumenSyncHandler(const LumenSyncHandler&) = delete;
  LumenSyncHandler& operator=(const LumenSyncHandler&) = delete;
  ~LumenSyncHandler() override;

  // content::WebUIMessageHandler:
  void RegisterMessages() override;
  void OnJavascriptAllowed() override;
  void OnJavascriptDisallowed() override;

  // LumenSyncService::Observer:
  void OnSyncStateChanged() override;

 private:
  void HandleGetStatus(const base::ListValue& args);
  void HandleTestConnection(const base::ListValue& args);
  void HandleLogin(const base::ListValue& args);
  void HandleTriggerSync(const base::ListValue& args);
  void HandleSetToggle(const base::ListValue& args);
  void HandleDisconnect(const base::ListValue& args);

  void EmitStatus();

  raw_ptr<Profile> profile_;
  base::ScopedObservation<LumenSyncService, LumenSyncService::Observer>
      observation_{this};
};

}  // namespace kestrel

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SYNC_HANDLER_H_
