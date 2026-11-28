// Copyright 2026 Kestrel Browser Authors.
// Privileged WebUI controller & message handler for `chrome://kestrel-chrome`.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_CHROME_UI_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_CHROME_UI_H_

#include "base/values.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/browser/webui_config.h"

namespace kestrel {

inline constexpr char kChromeKestrelHost[] = "kestrel-chrome";
inline constexpr char kChromeKestrelURL[] = "chrome://kestrel-chrome/";

class KestrelChromeUI;

class KestrelChromeUIConfig
    : public content::DefaultWebUIConfig<KestrelChromeUI> {
 public:
  KestrelChromeUIConfig();
  ~KestrelChromeUIConfig() override = default;
};

class KestrelChromeMessageHandler : public content::WebUIMessageHandler {
 public:
  KestrelChromeMessageHandler() = default;
  KestrelChromeMessageHandler(const KestrelChromeMessageHandler&) = delete;
  KestrelChromeMessageHandler& operator=(const KestrelChromeMessageHandler&) =
      delete;
  ~KestrelChromeMessageHandler() override = default;

  // content::WebUIMessageHandler:
  void RegisterMessages() override;

 private:
  void HandleAction(const base::ListValue& args);
};

class KestrelChromeUI : public content::WebUIController {
 public:
  explicit KestrelChromeUI(content::WebUI* web_ui);
  KestrelChromeUI(const KestrelChromeUI&) = delete;
  KestrelChromeUI& operator=(const KestrelChromeUI&) = delete;
  ~KestrelChromeUI() override = default;
};

}  // namespace kestrel

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_CHROME_UI_H_
