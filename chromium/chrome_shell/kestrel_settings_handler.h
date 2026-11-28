// Copyright 2026 Kestrel Browser Authors.
// WebUIMessageHandler bridging `kestrel://settings` IPC to Chromium's
// `PrefService`, `HostContentSettingsMap`, `BrowsingDataRemover`, and
// `kestrel_privacy_ffi`.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_SETTINGS_HANDLER_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_SETTINGS_HANDLER_H_

#include "base/values.h"
#include "content/public/browser/web_ui_message_handler.h"

namespace kestrel {

class KestrelSettingsMessageHandler : public content::WebUIMessageHandler {
 public:
  KestrelSettingsMessageHandler() = default;
  KestrelSettingsMessageHandler(const KestrelSettingsMessageHandler&) = delete;
  KestrelSettingsMessageHandler& operator=(
      const KestrelSettingsMessageHandler&) = delete;
  ~KestrelSettingsMessageHandler() override = default;

  // content::WebUIMessageHandler:
  void RegisterMessages() override;

 private:
  void HandleSettingsMessage(const base::ListValue& args);
  void PushSettingsPayload(bool cleared = false, bool reset = false);
};

}  // namespace kestrel

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_SETTINGS_HANDLER_H_
