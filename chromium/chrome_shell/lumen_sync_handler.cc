// Copyright 2026 Lumen Browser Authors.

#include "chrome/browser/ui/kestrel_shell/lumen_sync_handler.h"

#include "base/functional/bind.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/web_ui.h"

namespace kestrel {

LumenSyncHandler::LumenSyncHandler(Profile* profile) : profile_(profile) {}

LumenSyncHandler::~LumenSyncHandler() = default;

void LumenSyncHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "lumenSyncGetStatus",
      base::BindRepeating(&LumenSyncHandler::HandleGetStatus,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "lumenSyncTestConnection",
      base::BindRepeating(&LumenSyncHandler::HandleTestConnection,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "lumenSyncLogin",
      base::BindRepeating(&LumenSyncHandler::HandleLogin,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "lumenSyncTrigger",
      base::BindRepeating(&LumenSyncHandler::HandleTriggerSync,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "lumenSyncSetToggle",
      base::BindRepeating(&LumenSyncHandler::HandleSetToggle,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "lumenSyncDisconnect",
      base::BindRepeating(&LumenSyncHandler::HandleDisconnect,
                          base::Unretained(this)));
}

void LumenSyncHandler::OnJavascriptAllowed() {
  if (auto* service = LumenSyncService::GetForProfile(profile_)) {
    if (!observation_.IsObservingSource(service)) {
      observation_.Observe(service);
    }
  }
  EmitStatus();
}

void LumenSyncHandler::OnJavascriptDisallowed() {
  observation_.Reset();
}

void LumenSyncHandler::OnSyncStateChanged() {
  EmitStatus();
}

void LumenSyncHandler::HandleGetStatus(const base::ListValue& args) {
  AllowJavascript();
  EmitStatus();
}

void LumenSyncHandler::HandleTestConnection(const base::ListValue& args) {
  AllowJavascript();
  if (args.empty() || !args[0].is_string()) {
    return;
  }
  if (auto* service = LumenSyncService::GetForProfile(profile_)) {
    service->TestConnection(args[0].GetString());
  }
}

void LumenSyncHandler::HandleLogin(const base::ListValue& args) {
  AllowJavascript();
  if (args.empty() || !args[0].is_dict()) {
    return;
  }
  const base::DictValue& dict = args[0].GetDict();
  const std::string* raw_url = dict.FindString("serverUrl");
  const std::string* username = dict.FindString("username");
  const std::string* password = dict.FindString("password");
  const std::string* passphrase = dict.FindString("passphrase");
  const std::string* device_name = dict.FindString("deviceName");
  bool is_register = dict.FindBool("register").value_or(false);
  if (!raw_url || !username || !password) {
    return;
  }
  if (auto* service = LumenSyncService::GetForProfile(profile_)) {
    service->Login(*raw_url, *username, *password,
                   passphrase ? *passphrase : "",
                   device_name ? *device_name : "Lumen Desktop", is_register);
  }
}

void LumenSyncHandler::HandleTriggerSync(const base::ListValue& args) {
  AllowJavascript();
  if (auto* service = LumenSyncService::GetForProfile(profile_)) {
    service->TriggerSync();
  }
}

void LumenSyncHandler::HandleSetToggle(const base::ListValue& args) {
  AllowJavascript();
  if (args.size() < 2 || !args[0].is_string() || !args[1].is_bool()) {
    return;
  }
  if (auto* service = LumenSyncService::GetForProfile(profile_)) {
    service->SetToggle(args[0].GetString(), args[1].GetBool());
  }
}

void LumenSyncHandler::HandleDisconnect(const base::ListValue& args) {
  AllowJavascript();
  if (auto* service = LumenSyncService::GetForProfile(profile_)) {
    service->Disconnect();
  }
}

void LumenSyncHandler::EmitStatus() {
  if (!IsJavascriptAllowed()) {
    return;
  }
  if (auto* service = LumenSyncService::GetForProfile(profile_)) {
    FireWebUIListener("lumen-sync-status-changed", service->BuildStatusDict());
  }
}

}  // namespace kestrel
