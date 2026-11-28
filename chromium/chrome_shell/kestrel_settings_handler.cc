// Copyright 2026 Kestrel Browser Authors.

#include "chrome/browser/ui/kestrel_shell/kestrel_settings_handler.h"

#include <string>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/common/pref_names.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#if defined(KESTREL_ENABLE_PRIVACY_FFI)
#include "kestrel/privacy_ffi/lib.rs.h"
#endif
#include "url/gurl.h"

namespace kestrel {

namespace {

int32_t BlockerLevelToInt(const std::string& s) {
  if (s == "off") return 0;
  if (s == "light") return 1;
  if (s == "aggressive") return 3;
  return 2;  // strong
}

ContentSettingsType PermissionKeyToType(const std::string& key) {
  if (key == "geolocation") return ContentSettingsType::GEOLOCATION;
  if (key == "camera") return ContentSettingsType::MEDIASTREAM_CAMERA;
  if (key == "microphone") return ContentSettingsType::MEDIASTREAM_MIC;
  if (key == "notifications") return ContentSettingsType::NOTIFICATIONS;
  if (key == "clipboard") return ContentSettingsType::CLIPBOARD_READ_WRITE;
  if (key == "midi") return ContentSettingsType::MIDI_SYSEX;
  return ContentSettingsType::DEFAULT;
}

}  // namespace

void KestrelSettingsMessageHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "kestrelSettings",
      base::BindRepeating(&KestrelSettingsMessageHandler::HandleSettingsMessage,
                          base::Unretained(this)));
}

void KestrelSettingsMessageHandler::HandleSettingsMessage(
    const base::ListValue& args) {
  if (args.empty() || !args[0].is_dict()) {
    return;
  }
  const base::DictValue& msg = args[0].GetDict();
  const std::string* method = msg.FindString("method");
  if (!method) {
    return;
  }
  const base::DictValue* params = msg.FindDict("params");

  Profile* profile = Profile::FromWebUI(web_ui());
  PrefService* prefs = profile ? profile->GetPrefs() : nullptr;

  if (*method == "page.ready") {
    PushSettingsPayload();
    return;
  }

  if (*method == "settings.set" && params && prefs) {
    const std::string* key = params->FindString("key");
    const base::Value* val = params->Find("value");
    if (key && val) {
      if (*key == "passwords.offer_save" && val->is_bool()) {
        prefs->SetBoolean(password_manager::prefs::kCredentialsEnableService,
                          val->GetBool());
      } else if (*key == "passwords.autofill" && val->is_bool()) {
        prefs->SetBoolean(
            password_manager::prefs::kCredentialsEnableAutosignin,
            val->GetBool());
      } else if (*key == "downloads.ask_location" && val->is_bool()) {
        prefs->SetBoolean(prefs::kPromptForDownload, val->GetBool());
      } else if (*key == "privacy.blocker_level" && val->is_string()) {
#if defined(KESTREL_ENABLE_PRIVACY_FFI)
        kestrel::privacy_ffi::set_privacy_config(
            BlockerLevelToInt(val->GetString()), true, true, true);
#else
        (void)BlockerLevelToInt(val->GetString());
#endif
      }
    }
    PushSettingsPayload();
    return;
  }

  if (*method == "settings.clear_data" && profile) {
    auto* remover = profile->GetBrowsingDataRemover();
    if (remover) {
      base::Time delete_begin = base::Time();
      if (params) {
        if (const std::string* range = params->FindString("range")) {
          if (*range == "hour") {
            delete_begin = base::Time::Now() - base::Hours(1);
          } else if (*range == "day") {
            delete_begin = base::Time::Now() - base::Days(1);
          } else if (*range == "week") {
            delete_begin = base::Time::Now() - base::Days(7);
          }
        }
      }
      uint64_t mask = content::BrowsingDataRemover::DATA_TYPE_CACHE;
      if (!params || params->FindBool("history").value_or(true)) {
        mask |= content::BrowsingDataRemover::DATA_TYPE_COOKIES;
      }
      if (params && params->FindBool("site_settings").value_or(false)) {
        mask |= content::BrowsingDataRemover::DATA_TYPE_DOM_STORAGE;
      }
      remover->Remove(delete_begin, base::Time::Max(), mask,
                      content::BrowsingDataRemover::ORIGIN_TYPE_UNPROTECTED_WEB);
    }
    PushSettingsPayload(/*cleared=*/true, /*reset=*/false);
    return;
  }

  if (*method == "permissions.set" && params && profile) {
    const std::string* origin = params->FindString("origin");
    const std::string* perm = params->FindString("permission");
    const std::string* decision = params->FindString("decision");
    if (origin && perm && decision) {
      ContentSettingsType type = PermissionKeyToType(*perm);
      if (type != ContentSettingsType::DEFAULT) {
        auto* map = HostContentSettingsMapFactory::GetForProfile(profile);
        ContentSetting cs = CONTENT_SETTING_ASK;
        if (*decision == "allow") cs = CONTENT_SETTING_ALLOW;
        if (*decision == "block") cs = CONTENT_SETTING_BLOCK;
        map->SetContentSettingDefaultScope(GURL(*origin), GURL(*origin), type,
                                             cs);
      }
    }
    PushSettingsPayload();
    return;
  }

  if (*method == "profiles.incognito") {
    if (BrowserWindowInterface* bwi =
            GlobalBrowserCollection::GetInstance()->FindBrowserWithTab(
                web_ui()->GetWebContents())) {
      chrome::NewIncognitoWindow(bwi->GetProfile());
    }
    return;
  }

  if (*method == "settings.reset_defaults") {
#if defined(KESTREL_ENABLE_PRIVACY_FFI)
    kestrel::privacy_ffi::set_privacy_config(2, true, true, true);
#endif
    PushSettingsPayload(/*cleared=*/false, /*reset=*/true);
  }
}

void KestrelSettingsMessageHandler::PushSettingsPayload(bool cleared,
                                                        bool reset) {
  Profile* profile = Profile::FromWebUI(web_ui());
  PrefService* prefs = profile ? profile->GetPrefs() : nullptr;

  base::DictValue pref_dict;
  if (prefs) {
    pref_dict.Set("passwords.offer_save",
                  prefs->GetBoolean(
                      password_manager::prefs::kCredentialsEnableService));
    pref_dict.Set("passwords.autofill",
                  prefs->GetBoolean(
                      password_manager::prefs::kCredentialsEnableAutosignin));
    pref_dict.Set("downloads.ask_location",
                  prefs->GetBoolean(prefs::kPromptForDownload));
  }

  base::DictValue payload;
  payload.Set("prefs", std::move(pref_dict));
  if (cleared) payload.Set("cleared", true);
  if (reset) payload.Set("reset", true);

  std::string json = base::WriteJson(payload).value_or("{}");
  std::string js = "window.__kestrelPageData && window.__kestrelPageData(" +
                   json + ");";
  if (auto* wc = web_ui()->GetWebContents()) {
    if (auto* rfh = wc->GetPrimaryMainFrame()) {
      rfh->ExecuteJavaScriptForTests(base::UTF8ToUTF16(js),
                                     base::NullCallback(), /*world_id=*/0);
    }
  }
}

}  // namespace kestrel
