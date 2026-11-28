// Copyright 2026 Kestrel Browser Authors.

#include "chrome/browser/ui/kestrel_shell/kestrel_chrome_ui.h"
#include "chrome/browser/ui/kestrel_shell/kestrel_settings_handler.h"

#include <string>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/path_service.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/devtools/devtools_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "url/gurl.h"

namespace kestrel {

namespace {

bool ShouldHandleWebUIRequest(const std::string& path) {
  return path.empty() || path == "chrome.html" || path == "popover.html" ||
         path == "settings.html";
}

scoped_refptr<base::RefCountedMemory> ReadWebUIFile(
    const base::FilePath& res_path,
    const std::string& filename) {
  std::string html;
  if (!base::ReadFileToString(res_path, &html)) {
    html = "<!doctype html><html><body>Missing Kestrel WebUI resource: " +
           filename + "</body></html>";
  }
  return base::MakeRefCounted<base::RefCountedString>(std::move(html));
}

void HandleWebUIRequest(
    const std::string& path,
    content::WebUIDataSource::GotDataCallback callback) {
  std::string filename = path.empty() ? "chrome.html" : path;
  base::FilePath exe_dir;
  base::PathService::Get(base::DIR_EXE, &exe_dir);
  base::FilePath res_path =
      exe_dir.AppendASCII("kestrel_webui").AppendASCII(filename);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ReadWebUIFile, std::move(res_path), std::move(filename)),
      std::move(callback));
}

}  // namespace

KestrelChromeUIConfig::KestrelChromeUIConfig()
    : DefaultWebUIConfig("chrome", kChromeKestrelHost) {}

KestrelChromeUI::KestrelChromeUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  Profile* profile = Profile::FromWebUI(web_ui);
  content::WebUIDataSource* source =
      content::WebUIDataSource::CreateAndAdd(profile, kChromeKestrelHost);
  source->SetRequestFilter(base::BindRepeating(&ShouldHandleWebUIRequest),
                           base::BindRepeating(&HandleWebUIRequest));
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ScriptSrc,
      "script-src 'self' 'unsafe-inline';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::StyleSrc,
      "style-src 'self' 'unsafe-inline';");
  web_ui->AddMessageHandler(std::make_unique<KestrelChromeMessageHandler>());
  web_ui->AddMessageHandler(std::make_unique<KestrelSettingsMessageHandler>());
}

void KestrelChromeMessageHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "kestrelAction",
      base::BindRepeating(&KestrelChromeMessageHandler::HandleAction,
                          base::Unretained(this)));
}

void KestrelChromeMessageHandler::HandleAction(const base::ListValue& args) {
  if (args.empty() || !args[0].is_dict()) {
    return;
  }
  const base::DictValue& action = args[0].GetDict();
  const std::string* type = action.FindString("type");
  if (!type) {
    return;
  }

  BrowserWindowInterface* browser =
      GlobalBrowserCollection::GetInstance()->FindBrowserWithTab(
          web_ui()->GetWebContents());
  if (!browser) {
    browser = GetLastActiveBrowserWindowInterfaceWithAnyProfile();
  }
  if (!browser) {
    return;
  }

  if (*type == "new_tab") {
    chrome::NewTab(browser, NewTabTypes::kNoUserAction);
  } else if (*type == "close_tab") {
    if (auto idx = action.FindInt("index")) {
      browser->GetTabStripModel()->CloseWebContentsAt(
          *idx, TabCloseTypes::CLOSE_USER_GESTURE);
    } else {
      chrome::CloseTab(browser);
    }
  } else if (*type == "activate_tab") {
    if (auto idx = action.FindInt("index")) {
      browser->GetTabStripModel()->ActivateTabAt(*idx);
    }
  } else if (*type == "back") {
    chrome::GoBack(browser, WindowOpenDisposition::kCurrentTab);
  } else if (*type == "forward") {
    chrome::GoForward(browser, WindowOpenDisposition::kCurrentTab);
  } else if (*type == "reload") {
    chrome::Reload(browser, WindowOpenDisposition::kCurrentTab);
  } else if (*type == "home") {
    chrome::Home(browser, WindowOpenDisposition::kCurrentTab);
  } else if (*type == "open_devtools") {
    chrome::ToggleDevToolsWindow(
        browser, DevToolsToggleAction::Show(),
        DevToolsOpenedByAction::kMainMenuOrMainShortcut);
  } else if (*type == "omnibox_submit") {
    if (const std::string* input = action.FindString("input")) {
      GURL url(*input);
      if (!url.is_valid()) {
        url = GURL("https://duckduckgo.com/?q=" + *input);
      }
      browser->OpenGURL(url, WindowOpenDisposition::kNewForegroundTab);
    }
  }
}

}  // namespace kestrel
