// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_update_service.h"

#include <algorithm>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/no_destructor.h"
#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "base/values.h"
#include "base/version.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/download/public/common/download_url_parameters.h"
#include "content/public/browser/download_manager.h"
#include "net/http/http_request_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace lumen {

namespace {

constexpr char kGitHubLatestReleaseUrl[] =
    "https://api.github.com/repos/Sidharth-Prabhu/Lumen-Browser/releases/"
    "latest";
constexpr char kGitHubReleasesFallbackUrl[] =
    "https://github.com/Sidharth-Prabhu/Lumen-Browser/releases";
constexpr size_t kMaxResponseBytes = 512 * 1024;
constexpr base::TimeDelta kRequestTimeout = base::Seconds(15);
constexpr base::TimeDelta kStartupCheckDelay = base::Seconds(8);
constexpr base::TimeDelta kPeriodicCheckInterval = base::Hours(6);

constexpr net::NetworkTrafficAnnotationTag kLumenUpdateTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("lumen_github_update_check", R"(
      semantics {
        sender: "Lumen Update Service"
        description:
          "Checks GitHub Releases for newer versions of Lumen Browser."
        trigger:
          "Periodically on browser startup/timer or when the user opens "
          "About Lumen in Settings."
        data: "None (GET request to public GitHub Releases API)."
        destination: OTHER
      }
      policy {
        cookies_allowed: NO
        setting: "Cannot be disabled; checks public release metadata only."
      })");

std::string NormalizeVersionString(std::string_view tag) {
  std::string_view s = base::TrimWhitespaceASCII(tag, base::TRIM_ALL);
  if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) {
    s.remove_prefix(1);
  }
  const size_t dash = s.find('-');
  if (dash != std::string_view::npos) {
    s = s.substr(0, dash);
  }
  const size_t plus = s.find('+');
  if (plus != std::string_view::npos) {
    s = s.substr(0, plus);
  }
  return std::string(s);
}

int ScoreAssetForCurrentPlatform(std::string_view raw_name) {
  const std::string name = base::ToLowerASCII(raw_name);
  if (name.ends_with(".sha256") || name.ends_with(".sig") ||
      name.ends_with(".asc") || name.ends_with(".txt")) {
    return -1;
  }

#if BUILDFLAG(IS_MAC)
  const bool is_mac_asset =
      name.contains("mac") || name.contains("darwin") || name.contains("osx");
  const bool is_archive = name.ends_with(".dmg") || name.ends_with(".zip");
  if (!is_mac_asset && !name.ends_with(".dmg")) {
    return -1;
  }
  int score = is_archive ? 10 : 1;
  if (name.ends_with(".dmg")) {
    score += 5;
  }
#if defined(ARCH_CPU_ARM64)
  if (name.contains("arm64") || name.contains("aarch64")) {
    score += 20;
  } else if (name.contains("universal")) {
    score += 15;
  } else if (name.contains("x86_64") || name.contains("x64") ||
             name.contains("intel")) {
    score -= 10;
  }
#else
  if (name.contains("x86_64") || name.contains("x64") ||
      name.contains("intel")) {
    score += 20;
  } else if (name.contains("universal")) {
    score += 15;
  } else if (name.contains("arm64") || name.contains("aarch64")) {
    score -= 10;
  }
#endif
  return score;
#elif BUILDFLAG(IS_WIN)
  const bool is_win_asset = name.contains("win") || name.ends_with(".exe") ||
                            name.ends_with(".msi");
  if (!is_win_asset) {
    return -1;
  }
  int score = 10;
  if (name.ends_with(".exe")) {
    score += 10;
  } else if (name.ends_with(".msi")) {
    score += 8;
  } else if (name.ends_with(".zip")) {
    score += 4;
  }
  if (name.contains("x64") || name.contains("amd64") ||
      name.contains("win64")) {
    score += 10;
  }
  return score;
#else
  const bool is_linux_asset =
      name.contains("linux") || name.ends_with(".appimage") ||
      name.ends_with(".deb") || name.ends_with(".tar.gz");
  if (!is_linux_asset) {
    return -1;
  }
  int score = 10;
  if (name.ends_with(".appimage")) {
    score += 10;
  } else if (name.ends_with(".deb")) {
    score += 8;
  } else if (name.ends_with(".tar.gz")) {
    score += 5;
  }
  return score;
#endif
}

}  // namespace

LumenUpdateInfo::LumenUpdateInfo() = default;
LumenUpdateInfo::LumenUpdateInfo(const LumenUpdateInfo&) = default;
LumenUpdateInfo& LumenUpdateInfo::operator=(const LumenUpdateInfo&) = default;
LumenUpdateInfo::LumenUpdateInfo(LumenUpdateInfo&&) = default;
LumenUpdateInfo& LumenUpdateInfo::operator=(LumenUpdateInfo&&) = default;
LumenUpdateInfo::~LumenUpdateInfo() = default;

// static
LumenUpdateService* LumenUpdateService::GetInstance() {
  static base::NoDestructor<LumenUpdateService> instance;
  return instance.get();
}

LumenUpdateService::LumenUpdateService() = default;
LumenUpdateService::~LumenUpdateService() = default;

void LumenUpdateService::EnsureStarted() {
  if (started_) {
    return;
  }
  started_ = true;
  startup_timer_.Start(
      FROM_HERE, kStartupCheckDelay,
      base::BindOnce(&LumenUpdateService::CheckForUpdates,
                     weak_factory_.GetWeakPtr(), /*user_initiated=*/false));
  periodic_timer_.Start(
      FROM_HERE, kPeriodicCheckInterval,
      base::BindRepeating(&LumenUpdateService::CheckForUpdates,
                          weak_factory_.GetWeakPtr(),
                          /*user_initiated=*/false));
}

void LumenUpdateService::CheckForUpdates(bool user_initiated) {
  if (url_loader_) {
    return;
  }
  if (!g_browser_process || !g_browser_process->shared_url_loader_factory()) {
    if (user_initiated) {
      info_.status = LumenUpdateStatus::kError;
      info_.error_message = "Network service unavailable.";
      NotifyObservers();
    }
    return;
  }

  info_.status = LumenUpdateStatus::kChecking;
  info_.error_message.clear();
  NotifyObservers();

  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL(kGitHubLatestReleaseUrl);
  request->method = net::HttpRequestHeaders::kGetMethod;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->headers.SetHeader("Accept", "application/vnd.github+json");
  request->headers.SetHeader("User-Agent",
                             std::string("Lumen-Browser/") + kLumenVersion);

  url_loader_ = network::SimpleURLLoader::Create(std::move(request),
                                                 kLumenUpdateTrafficAnnotation);
  url_loader_->SetTimeoutDuration(kRequestTimeout);
  url_loader_->DownloadToString(
      g_browser_process->shared_url_loader_factory().get(),
      base::BindOnce(&LumenUpdateService::OnFetchComplete,
                     weak_factory_.GetWeakPtr(), user_initiated),
      kMaxResponseBytes);
}

void LumenUpdateService::OnFetchComplete(bool user_initiated,
                                         std::optional<std::string> body) {
  int response_code = 0;
  if (url_loader_ && url_loader_->ResponseInfo() &&
      url_loader_->ResponseInfo()->headers) {
    response_code = url_loader_->ResponseInfo()->headers->response_code();
  }
  url_loader_.reset();

  if (!body.has_value() || response_code < 200 || response_code >= 300) {
    if (response_code == 404) {
      // No published releases on GitHub yet: treat current version as up to date.
      info_.status = LumenUpdateStatus::kUpToDate;
      info_.latest_version = kLumenVersion;
      info_.release_url = kGitHubReleasesFallbackUrl;
      info_.error_message.clear();
      NotifyObservers();
      return;
    }
    info_.status = user_initiated ? LumenUpdateStatus::kError
                                  : LumenUpdateStatus::kIdle;
    info_.error_message =
        response_code > 0
            ? ("GitHub returned HTTP " + std::to_string(response_code))
            : "Could not reach GitHub Releases.";
    NotifyObservers();
    return;
  }

  std::optional<base::Value> parsed =
      base::JSONReader::Read(*body, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  if (!parsed || !parsed->is_dict()) {
    info_.status = LumenUpdateStatus::kError;
    info_.error_message = "Invalid release metadata from GitHub.";
    NotifyObservers();
    return;
  }

  const base::DictValue& dict = parsed->GetDict();
  if (dict.FindBool("draft").value_or(false) ||
      dict.FindBool("prerelease").value_or(false)) {
    info_.status = LumenUpdateStatus::kUpToDate;
    info_.latest_version = kLumenVersion;
    NotifyObservers();
    return;
  }

  const std::string* tag_name = dict.FindString("tag_name");
  if (!tag_name) {
    info_.status = LumenUpdateStatus::kError;
    info_.error_message = "Missing tag_name in GitHub release.";
    NotifyObservers();
    return;
  }

  const std::string latest_norm = NormalizeVersionString(*tag_name);
  const base::Version current_ver(kLumenVersion);
  const base::Version latest_ver(latest_norm);
  if (!latest_ver.IsValid() || !current_ver.IsValid()) {
    info_.status = LumenUpdateStatus::kError;
    info_.error_message = "Invalid version format: " + *tag_name;
    NotifyObservers();
    return;
  }

  info_.latest_version = latest_norm;
  info_.release_name =
      dict.FindString("name") ? *dict.FindString("name") : *tag_name;
  info_.release_notes =
      dict.FindString("body") ? *dict.FindString("body") : std::string();
  info_.release_url = dict.FindString("html_url")
                          ? *dict.FindString("html_url")
                          : kGitHubReleasesFallbackUrl;
  info_.download_url.clear();
  info_.asset_name.clear();
  info_.asset_size_bytes = 0;

  if (const base::ListValue* assets = dict.FindList("assets")) {
    int best_score = -1;
    for (const base::Value& entry : *assets) {
      const base::DictValue* asset = entry.GetIfDict();
      if (!asset) {
        continue;
      }
      const std::string* name = asset->FindString("name");
      const std::string* dl_url = asset->FindString("browser_download_url");
      if (!name || !dl_url) {
        continue;
      }
      const int score = ScoreAssetForCurrentPlatform(*name);
      if (score > best_score) {
        best_score = score;
        info_.asset_name = *name;
        info_.download_url = *dl_url;
        info_.asset_size_bytes =
            static_cast<int64_t>(asset->FindDouble("size").value_or(0.0));
      }
    }
  }

  info_.status = (latest_ver > current_ver) ? LumenUpdateStatus::kUpdateAvailable
                                            : LumenUpdateStatus::kUpToDate;
  info_.error_message.clear();
  NotifyObservers();
}

void LumenUpdateService::DownloadOrOpenUpdate(BrowserWindowInterface* browser) {
  if (!browser) {
    return;
  }
  Profile* profile = browser->GetProfile();
  if (!info_.download_url.empty() && profile) {
    if (content::DownloadManager* dm = profile->GetDownloadManager()) {
      auto params = std::make_unique<download::DownloadUrlParameters>(
          GURL(info_.download_url), kLumenUpdateTrafficAnnotation);
      params->set_download_source(download::DownloadSource::FROM_RENDERER);
      dm->DownloadUrl(std::move(params));
      return;
    }
  }

  const GURL target(info_.release_url.empty() ? kGitHubReleasesFallbackUrl
                                              : info_.release_url);
  browser->OpenGURL(target, WindowOpenDisposition::kNewForegroundTab);
}

void LumenUpdateService::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void LumenUpdateService::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

void LumenUpdateService::NotifyObservers() {
  for (Observer& observer : observers_) {
    observer.OnLumenUpdateStateChanged(info_);
  }
}

}  // namespace lumen
