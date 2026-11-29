// Copyright 2026 Lumen Browser Authors.
// WebUI controller & message handler for `lumen://private-space`.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PRIVATE_SPACE_UI_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PRIVATE_SPACE_UI_H_

#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/browser/webui_config.h"

namespace lumen {

inline constexpr char kChromePrivateSpaceHost[] = "private-space";

class LumenPrivateSpaceUI;

class LumenPrivateSpaceUIConfig
    : public content::DefaultWebUIConfig<LumenPrivateSpaceUI> {
 public:
  LumenPrivateSpaceUIConfig();
  ~LumenPrivateSpaceUIConfig() override = default;
};

class LumenPrivateSpaceMessageHandler : public content::WebUIMessageHandler {
 public:
  LumenPrivateSpaceMessageHandler();
  LumenPrivateSpaceMessageHandler(const LumenPrivateSpaceMessageHandler&) =
      delete;
  LumenPrivateSpaceMessageHandler& operator=(
      const LumenPrivateSpaceMessageHandler&) = delete;
  ~LumenPrivateSpaceMessageHandler() override;

  // content::WebUIMessageHandler:
  void RegisterMessages() override;

 private:
  void HandleAction(const base::ListValue& args);
  void SendState();
  void OnStorageUsage(int64_t bytes);

  base::WeakPtrFactory<LumenPrivateSpaceMessageHandler> weak_factory_{this};
};

class LumenPrivateSpaceUI : public content::WebUIController {
 public:
  explicit LumenPrivateSpaceUI(content::WebUI* web_ui);
  LumenPrivateSpaceUI(const LumenPrivateSpaceUI&) = delete;
  LumenPrivateSpaceUI& operator=(const LumenPrivateSpaceUI&) = delete;
  ~LumenPrivateSpaceUI() override = default;
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PRIVATE_SPACE_UI_H_
