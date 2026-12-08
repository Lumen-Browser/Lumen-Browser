// Copyright 2026 Lumen Browser Authors.

#include "chrome/browser/ui/kestrel_shell/lumen_sync_service.h"

#include <algorithm>
#include <array>
#include <utility>

#include "base/base64.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/i18n/time_formatting.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_service.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_types.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/common/bookmark_metrics.h"
#include "components/history/core/browser/history_service.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/storage_partition.h"
#include "crypto/random.h"
#include "crypto/sha2.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension_set.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "third_party/boringssl/src/include/openssl/aead.h"
#include "third_party/boringssl/src/include/openssl/evp.h"
#include "url/gurl.h"

namespace kestrel {

namespace {

const void* const kLumenSyncServiceUserDataKey = &kLumenSyncServiceUserDataKey;
constexpr size_t kSyncKeyLen = 32;
constexpr size_t kNonceLen = 12;
constexpr size_t kPushBatchSize = 200;
constexpr base::TimeDelta kHealthCheckInterval = base::Seconds(30);

constexpr net::NetworkTrafficAnnotationTag kLumenSyncTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("lumen_self_hosted_sync", R"(
        semantics {
          sender: "Lumen Self-Hosted Sync"
          description:
            "Communicates with the user-configured self-hosted Lumen sync server."
          trigger: "User connects, signs in, triggers sync, or periodic healthcheck."
          data: "Authentication credentials and encrypted sync envelopes."
          destination: OTHER
        }
        policy {
          cookies_allowed: NO
          setting: "Users configure this in You and Lumen -> Turn on Sync."
          policy_exception_justification: "Self-hosted sync configured by user."
        })");

std::string NormalizeBaseUrl(const std::string& raw) {
  std::string trimmed;
  base::TrimWhitespaceASCII(raw, base::TRIM_ALL, &trimmed);
  while (!trimmed.empty() && trimmed.back() == '/') {
    trimmed.pop_back();
  }
  return trimmed;
}

int64_t NowMicros() {
  return (base::Time::Now() - base::Time::UnixEpoch()).InMicroseconds();
}

std::string DeterministicUuid(const std::string& kind,
                              const std::string& natural_key) {
  std::string input = "lumen-sync:" + kind + ":" + natural_key;
  std::string hash = crypto::SHA256HashString(input);
  std::array<uint8_t, 16> bytes{};
  std::copy_n(reinterpret_cast<const uint8_t*>(hash.data()), 16, bytes.begin());
  bytes[6] = (bytes[6] & 0x0f) | 0x40;
  bytes[8] = (bytes[8] & 0x3f) | 0x80;
  std::string hex = base::ToLowerASCII(base::HexEncode(bytes));
  return hex.substr(0, 8) + "-" + hex.substr(8, 4) + "-" + hex.substr(12, 4) +
         "-" + hex.substr(16, 4) + "-" + hex.substr(20, 12);
}

bool DeriveKey(const std::string& passphrase,
               const std::string& salt_b64,
               std::array<uint8_t, kSyncKeyLen>* out_key) {
  std::string salt_raw;
  if (!base::Base64Decode(salt_b64, &salt_raw)) {
    salt_raw = salt_b64;
  }
  std::string effective_pass =
      passphrase.empty() ? "lumen-default-key" : passphrase;
  return PKCS5_PBKDF2_HMAC(
             effective_pass.data(), effective_pass.size(),
             reinterpret_cast<const uint8_t*>(salt_raw.data()), salt_raw.size(),
             10000, EVP_sha256(), kSyncKeyLen, out_key->data()) == 1;
}

bool EncryptChaCha20Poly1305(const std::array<uint8_t, kSyncKeyLen>& key,
                             const std::string& aad,
                             const std::string& plaintext,
                             std::string* out_nonce_b64,
                             std::string* out_cipher_b64) {
  std::array<uint8_t, kNonceLen> nonce{};
  crypto::RandBytes(nonce);

  EVP_AEAD_CTX ctx;
  if (!EVP_AEAD_CTX_init(&ctx, EVP_aead_chacha20_poly1305(), key.data(),
                         key.size(), EVP_AEAD_DEFAULT_TAG_LENGTH, nullptr)) {
    return false;
  }

  std::vector<uint8_t> out(plaintext.size() + EVP_AEAD_MAX_OVERHEAD);
  size_t out_len = 0;
  int ok = EVP_AEAD_CTX_seal(
      &ctx, out.data(), &out_len, out.size(), nonce.data(), nonce.size(),
      reinterpret_cast<const uint8_t*>(plaintext.data()), plaintext.size(),
      reinterpret_cast<const uint8_t*>(aad.data()), aad.size());
  EVP_AEAD_CTX_cleanup(&ctx);
  if (!ok) {
    return false;
  }
  out.resize(out_len);
  *out_nonce_b64 = base::Base64Encode(nonce);
  *out_cipher_b64 = base::Base64Encode(out);
  return true;
}

bool DecryptChaCha20Poly1305(const std::array<uint8_t, kSyncKeyLen>& key,
                             const std::string& aad,
                             const std::string& nonce_b64,
                             const std::string& cipher_b64,
                             std::string* out_plaintext) {
  std::string nonce_raw;
  std::string cipher_raw;
  if (!base::Base64Decode(nonce_b64, &nonce_raw) ||
      !base::Base64Decode(cipher_b64, &cipher_raw) ||
      nonce_raw.size() != kNonceLen) {
    return false;
  }

  EVP_AEAD_CTX ctx;
  if (!EVP_AEAD_CTX_init(&ctx, EVP_aead_chacha20_poly1305(), key.data(),
                         key.size(), EVP_AEAD_DEFAULT_TAG_LENGTH, nullptr)) {
    return false;
  }

  std::vector<uint8_t> out(cipher_raw.size());
  size_t out_len = 0;
  int ok = EVP_AEAD_CTX_open(
      &ctx, out.data(), &out_len, out.size(),
      reinterpret_cast<const uint8_t*>(nonce_raw.data()), nonce_raw.size(),
      reinterpret_cast<const uint8_t*>(cipher_raw.data()), cipher_raw.size(),
      reinterpret_cast<const uint8_t*>(aad.data()), aad.size());
  EVP_AEAD_CTX_cleanup(&ctx);
  if (!ok) {
    return false;
  }
  out.resize(out_len);
  out_plaintext->assign(reinterpret_cast<const char*>(out.data()), out.size());
  return true;
}

void CollectBookmarkNodes(const bookmarks::BookmarkNode* node,
                          const std::string& parent_guid,
                          std::vector<base::DictValue>* out) {
  if (!node) {
    return;
  }
  if (!node->is_root()) {
    base::DictValue bm;
    bm.Set("guid", node->uuid().AsLowercaseString());
    if (!parent_guid.empty()) {
      bm.Set("parent_guid", parent_guid);
    }
    bm.Set("kind", node->is_folder() ? "folder" : "url");
    bm.Set("title", base::UTF16ToUTF8(node->GetTitle()));
    if (node->is_url()) {
      bm.Set("url", node->url().spec());
    }
    bm.Set("date_added_us",
           static_cast<double>(
               (node->date_added() - base::Time::UnixEpoch()).InMicroseconds()));
    bm.Set("date_modified_us",
           static_cast<double>(
               (node->date_folder_modified() - base::Time::UnixEpoch())
                   .InMicroseconds()));
    out->push_back(std::move(bm));
  }

  std::string my_guid =
      node->is_root() ? std::string() : node->uuid().AsLowercaseString();
  for (const auto& child : node->children()) {
    CollectBookmarkNodes(child.get(), my_guid, out);
  }
}

}  // namespace

// static
LumenSyncService* LumenSyncService::GetForProfile(Profile* profile) {
  if (!profile) {
    return nullptr;
  }
  auto* existing = static_cast<LumenSyncService*>(
      profile->GetUserData(kLumenSyncServiceUserDataKey));
  if (existing) {
    return existing;
  }
  auto created = std::make_unique<LumenSyncService>(profile);
  LumenSyncService* ptr = created.get();
  profile->SetUserData(kLumenSyncServiceUserDataKey, std::move(created));
  return ptr;
}

LumenSyncService::LumenSyncService(Profile* profile)
    : profile_(profile),
      state_path_(profile->GetPath().AppendASCII("lumen_sync.json")) {
  toggles_.Set("history", true);
  toggles_.Set("bookmark", true);
  toggles_.Set("password", true);
  toggles_.Set("space", true);
  toggles_.Set("theme", true);
  toggles_.Set("pref", true);
  toggles_.Set("extension", true);
  LoadStateFromDisk();
}

LumenSyncService::~LumenSyncService() {
  history_tracker_.TryCancelAll();
  health_timer_.Stop();
}

void LumenSyncService::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void LumenSyncService::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

void LumenSyncService::NotifyObservers() {
  for (Observer& obs : observers_) {
    obs.OnSyncStateChanged();
  }
}

void LumenSyncService::StartHealthTimerIfConnected() {
  if (!connected_ || server_url_.empty()) {
    health_timer_.Stop();
    return;
  }
  CheckHealth();
  if (!health_timer_.IsRunning()) {
    health_timer_.Start(FROM_HERE, kHealthCheckInterval,
                        base::BindRepeating(&LumenSyncService::CheckHealth,
                                            weak_factory_.GetWeakPtr()));
  }
}

void LumenSyncService::CheckHealth() {
  if (!connected_ || server_url_.empty()) {
    return;
  }
  GURL url(server_url_ + "/health");
  if (!url.is_valid()) {
    server_reachable_ = false;
    NotifyObservers();
    return;
  }

  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->method = "GET";
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;

  auto loader = network::SimpleURLLoader::Create(std::move(request),
                                                 kLumenSyncTrafficAnnotation);
  loader->SetTimeoutDuration(base::Seconds(8));
  auto* loader_ptr = loader.get();
  loader_ptr->DownloadToString(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&LumenSyncService::OnHealthCheckComplete,
                     weak_factory_.GetWeakPtr(), std::move(loader)),
      16 * 1024);
}

void LumenSyncService::OnHealthCheckComplete(
    std::unique_ptr<network::SimpleURLLoader> loader,
    std::optional<std::string> response_body) {
  bool reachable = false;
  if (response_body) {
    auto parsed =
        base::JSONReader::ReadDict(*response_body, base::JSON_PARSE_RFC);
    if (parsed && parsed->FindString("status")) {
      reachable = true;
    }
  }
  if (server_reachable_ != reachable) {
    server_reachable_ = reachable;
    if (!reachable && status_ == "idle") {
      status_ = "offline";
    } else if (reachable && status_ == "offline") {
      status_ = "idle";
    }
    NotifyObservers();
  }
}

void LumenSyncService::TestConnection(const std::string& raw_url) {
  std::string base_url = NormalizeBaseUrl(raw_url);
  GURL url(base_url + "/health");
  if (!url.is_valid() || (!url.SchemeIs("http") && !url.SchemeIs("https"))) {
    test_message_ = "Invalid URL (must start with http:// or https://)";
    NotifyObservers();
    return;
  }

  test_message_ = "Testing connection...";
  NotifyObservers();

  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->method = "GET";
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;

  auto loader = network::SimpleURLLoader::Create(std::move(request),
                                                 kLumenSyncTrafficAnnotation);
  loader->SetTimeoutDuration(base::Seconds(8));
  auto* loader_ptr = loader.get();
  loader_ptr->DownloadToString(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&LumenSyncService::OnTestConnectionComplete,
                     weak_factory_.GetWeakPtr(), std::move(loader)),
      64 * 1024);
}

void LumenSyncService::OnTestConnectionComplete(
    std::unique_ptr<network::SimpleURLLoader> loader,
    std::optional<std::string> response_body) {
  if (!response_body) {
    test_message_ = "Connection failed (net error " +
                    base::NumberToString(loader->NetError()) + ")";
    NotifyObservers();
    return;
  }
  auto parsed = base::JSONReader::ReadDict(*response_body, base::JSON_PARSE_RFC);
  if (parsed && parsed->FindString("status")) {
    const std::string* ver = parsed->FindString("version");
    test_message_ = "Connected! Server v" + (ver ? *ver : "unknown");
  } else {
    test_message_ = "Unexpected server response";
  }
  NotifyObservers();
}

void LumenSyncService::Login(const std::string& raw_url,
                             const std::string& username,
                             const std::string& password,
                             const std::string& passphrase,
                             const std::string& device_name,
                             bool is_register) {
  std::string base_url = NormalizeBaseUrl(raw_url);
  std::string endpoint =
      is_register ? "/api/v1/auth/register" : "/api/v1/auth/login";
  GURL url(base_url + endpoint);
  if (!url.is_valid()) {
    last_error_ = "Invalid server URL";
    NotifyObservers();
    return;
  }

  status_ = "syncing";
  status_message_ = is_register ? "Creating account..." : "Signing in...";
  last_error_.clear();
  test_message_.clear();
  NotifyObservers();

  std::string dev = device_name.empty() ? "Lumen Desktop" : device_name;

  base::DictValue payload;
  payload.Set("username", username);
  payload.Set("password", password);
  payload.Set("device_name", dev);

  std::string json_body;
  base::JSONWriter::Write(payload, &json_body);

  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->method = "POST";
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;

  auto loader = network::SimpleURLLoader::Create(std::move(request),
                                                 kLumenSyncTrafficAnnotation);
  loader->AttachStringForUpload(json_body, "application/json");
  auto* loader_ptr = loader.get();
  loader_ptr->DownloadToString(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&LumenSyncService::OnAuthComplete,
                     weak_factory_.GetWeakPtr(), std::move(loader), base_url,
                     username, dev, passphrase),
      64 * 1024);
}

void LumenSyncService::OnAuthComplete(
    std::unique_ptr<network::SimpleURLLoader> loader,
    std::string server_url,
    std::string username,
    std::string device_name,
    std::string passphrase,
    std::optional<std::string> response_body) {
  int response_code = 0;
  if (loader->ResponseInfo() && loader->ResponseInfo()->headers) {
    response_code = loader->ResponseInfo()->headers->response_code();
  }
  if (!response_body || response_code < 200 || response_code >= 300) {
    status_ = "disconnected";
    status_message_.clear();
    server_reachable_ = false;
    last_error_ = "Authentication failed (HTTP " +
                  base::NumberToString(response_code) + ")";
    NotifyObservers();
    return;
  }

  auto parsed = base::JSONReader::ReadDict(*response_body, base::JSON_PARSE_RFC);
  if (!parsed) {
    status_ = "disconnected";
    status_message_.clear();
    last_error_ = "Invalid server response";
    NotifyObservers();
    return;
  }

  const std::string* token = parsed->FindString("token");
  const std::string* user_id = parsed->FindString("user_id");
  const std::string* device_id = parsed->FindString("device_id");
  const std::string* salt = parsed->FindString("salt");
  if (!token || !user_id || !device_id || !salt) {
    status_ = "disconnected";
    status_message_.clear();
    last_error_ = "Missing auth fields in server response";
    NotifyObservers();
    return;
  }

  connected_ = true;
  server_reachable_ = true;
  server_url_ = std::move(server_url);
  username_ = std::move(username);
  device_name_ = std::move(device_name);
  passphrase_ = std::move(passphrase);
  token_ = *token;
  user_id_ = *user_id;
  device_id_ = *device_id;
  salt_ = *salt;
  last_error_.clear();
  status_ = "idle";
  SaveStateToDisk();
  StartHealthTimerIfConnected();

  TriggerSync();
}

void LumenSyncService::TriggerSync() {
  if (!connected_ || server_url_.empty() || token_.empty() ||
      status_ == "syncing") {
    return;
  }
  status_ = "syncing";
  status_message_ = "Pulling remote changes...";
  last_error_.clear();
  pulled_in_cycle_ = 0;
  pushed_in_cycle_ = 0;
  push_queue_.clear();
  pending_bookmarks_.clear();
  NotifyObservers();

  PullPage(last_seq_);
}

void LumenSyncService::PullPage(int64_t since) {
  GURL pull_url(server_url_ + "/api/v1/sync/pull?since=" +
                base::NumberToString(since) + "&limit=200");
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = pull_url;
  request->method = "GET";
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->headers.SetHeader("Authorization", "Bearer " + token_);

  auto loader = network::SimpleURLLoader::Create(std::move(request),
                                                 kLumenSyncTrafficAnnotation);
  loader->SetTimeoutDuration(base::Seconds(15));
  auto* loader_ptr = loader.get();
  loader_ptr->DownloadToString(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&LumenSyncService::OnPullComplete,
                     weak_factory_.GetWeakPtr(), std::move(loader)),
      4 * 1024 * 1024);
}

void LumenSyncService::OnPullComplete(
    std::unique_ptr<network::SimpleURLLoader> loader,
    std::optional<std::string> response_body) {
  int response_code = 0;
  if (loader->ResponseInfo() && loader->ResponseInfo()->headers) {
    response_code = loader->ResponseInfo()->headers->response_code();
  }
  if (!response_body || response_code < 200 || response_code >= 300) {
    status_ = "offline";
    server_reachable_ = false;
    status_message_ = "Sync pull failed";
    last_error_ = response_code > 0
                      ? ("Server returned HTTP " +
                         base::NumberToString(response_code))
                      : "Could not reach server during pull";
    pending_bookmarks_.clear();
    NotifyObservers();
    return;
  }
  server_reachable_ = true;
  bool has_more = false;
  auto parsed = base::JSONReader::ReadDict(*response_body, base::JSON_PARSE_RFC);
  if (parsed) {
    if (const base::ListValue* items = parsed->FindList("items")) {
      ApplyPulledItems(*items);
    }
    if (std::optional<int> seq = parsed->FindInt("latest_seq")) {
      last_seq_ = *seq;
    } else if (std::optional<double> seq_d = parsed->FindDouble("latest_seq")) {
      last_seq_ = static_cast<int64_t>(*seq_d);
    }
    has_more = parsed->FindBool("has_more").value_or(false);
  }

  if (has_more) {
    status_message_ = "Pulling remote changes (" +
                      base::NumberToString(pulled_in_cycle_) + " items)...";
    NotifyObservers();
    PullPage(last_seq_);
    return;
  }

  FlushPendingBookmarks();
  SaveStateToDisk();
  CollectAndPushAllData();
}

void LumenSyncService::ApplyPulledItems(const base::ListValue& items) {
  if (items.empty()) {
    return;
  }

  std::array<uint8_t, kSyncKeyLen> key{};
  DeriveKey(passphrase_, salt_, &key);

  for (const base::Value& item_val : items) {
    const base::DictValue* env = item_val.GetIfDict();
    if (!env) {
      continue;
    }
    const std::string* id = env->FindString("id");
    const std::string* kind = env->FindString("kind");
    const std::string* nonce_b64 = env->FindString("nonce");
    const std::string* cipher_b64 = env->FindString("ciphertext");
    bool deleted = env->FindBool("deleted").value_or(false);
    if (!id || !kind || !IsKindEnabled(*kind)) {
      continue;
    }

    if (deleted && (!nonce_b64 || !cipher_b64 || cipher_b64->empty())) {
      if (*kind == "space") {
        if (auto* spaces_svc = lumen::LumenSpacesService::GetForProfile(profile_)) {
          spaces_svc->DeleteSpaceFromSync(*id);
        }
      }
      ++pulled_in_cycle_;
      continue;
    }

    if (!nonce_b64 || !cipher_b64) {
      continue;
    }

    std::string aad = *id + ":" + *kind;
    std::string plaintext;
    if (!DecryptChaCha20Poly1305(key, aad, *nonce_b64, *cipher_b64,
                                 &plaintext)) {
      continue;
    }

    auto data = base::JSONReader::ReadDict(plaintext, base::JSON_PARSE_RFC);
    if (!data) {
      continue;
    }

    if (*kind == "bookmark") {
      ApplyPulledBookmark(*data, deleted);
    } else if (*kind == "pref") {
      ApplyPulledPref(*data, deleted);
    } else if (*kind == "theme") {
      ApplyPulledTheme(*data, deleted);
    } else if (*kind == "space") {
      ApplyPulledSpace(*data, deleted);
    } else if (*kind == "history") {
      ApplyPulledHistory(*data, deleted);
    }
    ++pulled_in_cycle_;
  }
}

void LumenSyncService::ApplyPulledBookmark(const base::DictValue& data,
                                           bool deleted) {
  base::DictValue item = data.Clone();
  item.Set("_deleted", deleted);
  pending_bookmarks_.push_back(std::move(item));
}

void LumenSyncService::FlushPendingBookmarks() {
  if (pending_bookmarks_.empty()) {
    return;
  }
  bookmarks::BookmarkModel* bm_model =
      BookmarkModelFactory::GetForBrowserContext(profile_);
  if (!bm_model || !bm_model->loaded()) {
    pending_bookmarks_.clear();
    return;
  }

  // First handle deletions.
  for (const base::DictValue& item : pending_bookmarks_) {
    if (!item.FindBool("_deleted").value_or(false)) {
      continue;
    }
    const std::string* guid_str = item.FindString("guid");
    if (!guid_str) {
      continue;
    }
    base::Uuid uuid = base::Uuid::ParseLowercase(*guid_str);
    if (!uuid.is_valid()) {
      continue;
    }
    const bookmarks::BookmarkNode* existing = bm_model->GetNodeByUuid(
        uuid,
        bookmarks::BookmarkModel::NodeTypeForUuidLookup::kLocalOrSyncableNodes);
    if (existing && !existing->is_root()) {
      bm_model->Remove(existing, bookmarks::metrics::BookmarkEditSource::kOther,
                       FROM_HERE);
    }
  }

  // Multi-pass insertion so parent folders are created before their children.
  std::vector<const base::DictValue*> remaining;
  for (const base::DictValue& item : pending_bookmarks_) {
    if (!item.FindBool("_deleted").value_or(false)) {
      remaining.push_back(&item);
    }
  }

  bool made_progress = true;
  while (!remaining.empty() && made_progress) {
    made_progress = false;
    std::vector<const base::DictValue*> next_remaining;
    for (const base::DictValue* item : remaining) {
      const std::string* guid_str = item->FindString("guid");
      const std::string* kind = item->FindString("kind");
      if (!guid_str || !kind) {
        continue;
      }
      base::Uuid uuid = base::Uuid::ParseLowercase(*guid_str);
      if (!uuid.is_valid()) {
        continue;
      }

      const bookmarks::BookmarkNode* existing = bm_model->GetNodeByUuid(
          uuid, bookmarks::BookmarkModel::NodeTypeForUuidLookup::
                    kLocalOrSyncableNodes);
      std::u16string title =
          base::UTF8ToUTF16(item->FindString("title") ? *item->FindString("title")
                                                      : std::string());

      if (existing) {
        if (existing->GetTitle() != title) {
          bm_model->SetTitle(existing, title,
                             bookmarks::metrics::BookmarkEditSource::kOther);
        }
        if (*kind == "url") {
          if (const std::string* url_str = item->FindString("url")) {
            GURL gurl(*url_str);
            if (gurl.is_valid() && existing->url() != gurl) {
              bm_model->SetURL(existing, gurl,
                               bookmarks::metrics::BookmarkEditSource::kOther);
            }
          }
        }
        made_progress = true;
        continue;
      }

      const bookmarks::BookmarkNode* parent = nullptr;
      if (const std::string* parent_guid_str = item->FindString("parent_guid");
          parent_guid_str && !parent_guid_str->empty()) {
        base::Uuid parent_uuid = base::Uuid::ParseLowercase(*parent_guid_str);
        if (parent_uuid.is_valid()) {
          parent = bm_model->GetNodeByUuid(
              parent_uuid, bookmarks::BookmarkModel::NodeTypeForUuidLookup::
                               kLocalOrSyncableNodes);
        }
        if (!parent) {
          next_remaining.push_back(item);
          continue;
        }
      } else {
        parent = bm_model->bookmark_bar_node();
      }

      std::optional<base::Time> added_time;
      if (std::optional<double> added_us = item->FindDouble("date_added_us")) {
        added_time =
            base::Time::UnixEpoch() + base::Microseconds(static_cast<int64_t>(*added_us));
      }

      if (*kind == "folder") {
        bm_model->AddFolder(parent, parent->children().size(), title, nullptr,
                            added_time, uuid);
        made_progress = true;
      } else if (*kind == "url") {
        const std::string* url_str = item->FindString("url");
        GURL gurl(url_str ? *url_str : std::string());
        if (gurl.is_valid()) {
          bm_model->AddURL(parent, parent->children().size(), title, gurl,
                           nullptr, added_time, uuid, /*added_by_user=*/false);
          made_progress = true;
        }
      }
    }
    remaining = std::move(next_remaining);
  }

  // Any remaining items whose parent folder wasn't found go into bookmark bar.
  for (const base::DictValue* item : remaining) {
    const std::string* guid_str = item->FindString("guid");
    const std::string* kind = item->FindString("kind");
    if (!guid_str || !kind) {
      continue;
    }
    base::Uuid uuid = base::Uuid::ParseLowercase(*guid_str);
    if (!uuid.is_valid()) {
      continue;
    }
    const bookmarks::BookmarkNode* parent = bm_model->bookmark_bar_node();
    std::u16string title =
        base::UTF8ToUTF16(item->FindString("title") ? *item->FindString("title")
                                                    : std::string());
    if (*kind == "folder") {
      bm_model->AddFolder(parent, parent->children().size(), title, nullptr,
                          std::nullopt, uuid);
    } else if (*kind == "url") {
      const std::string* url_str = item->FindString("url");
      GURL gurl(url_str ? *url_str : std::string());
      if (gurl.is_valid()) {
        bm_model->AddURL(parent, parent->children().size(), title, gurl,
                         nullptr, std::nullopt, uuid, /*added_by_user=*/false);
      }
    }
  }

  pending_bookmarks_.clear();
}

void LumenSyncService::ApplyPulledPref(const base::DictValue& data,
                                       bool deleted) {
  PrefService* prefs = profile_->GetPrefs();
  if (!prefs) {
    return;
  }
  const std::string* key = data.FindString("key");
  if (!key || key->empty() || !prefs->FindPreference(*key)) {
    return;
  }
  if (deleted) {
    prefs->ClearPref(*key);
    return;
  }
  if (const base::Value* val = data.Find("value")) {
    prefs->Set(*key, *val);
  }
}

void LumenSyncService::ApplyPulledTheme(const base::DictValue& data,
                                        bool deleted) {
  PrefService* prefs = profile_->GetPrefs();
  if (!prefs) {
    return;
  }
  if (deleted) {
    prefs->ClearPref("extensions.theme.id");
    return;
  }
  if (const std::string* mode = data.FindString("mode")) {
    if (*mode == "system" || mode->empty()) {
      prefs->ClearPref("extensions.theme.id");
    } else {
      prefs->SetString("extensions.theme.id", *mode);
    }
  }
}

void LumenSyncService::ApplyPulledSpace(const base::DictValue& data,
                                        bool deleted) {
  auto* spaces_svc = lumen::LumenSpacesService::GetForProfile(profile_);
  if (!spaces_svc) {
    return;
  }
  if (deleted) {
    if (const std::string* sid = data.FindString("id")) {
      spaces_svc->DeleteSpaceFromSync(*sid);
    }
    return;
  }
  if (auto space = lumen::LumenSpace::FromDict(data)) {
    spaces_svc->UpsertSpaceFromSync(std::move(*space));
  }
}

void LumenSyncService::ApplyPulledHistory(const base::DictValue& data,
                                          bool deleted) {
  history::HistoryService* hist = HistoryServiceFactory::GetForProfile(
      profile_, ServiceAccessType::EXPLICIT_ACCESS);
  if (!hist) {
    return;
  }
  const std::string* url_str = data.FindString("url");
  if (!url_str) {
    return;
  }
  GURL gurl(*url_str);
  if (!gurl.is_valid()) {
    return;
  }
  if (deleted) {
    hist->DeleteURLs({gurl});
    return;
  }
  base::Time visit_time = base::Time::Now();
  if (std::optional<double> visit_us = data.FindDouble("last_visit_us")) {
    visit_time =
        base::Time::UnixEpoch() + base::Microseconds(static_cast<int64_t>(*visit_us));
  }
  hist->AddPage(gurl, visit_time, history::SOURCE_SYNCED);
  if (const std::string* title = data.FindString("title");
      title && !title->empty()) {
    hist->SetPageTitle(gurl, base::UTF8ToUTF16(*title));
  }
}

bool LumenSyncService::IsKindEnabled(const std::string& kind) const {
  return toggles_.FindBool(kind).value_or(true);
}

base::DictValue LumenSyncService::MakeEncryptedEnvelope(
    const std::string& kind,
    const std::string& natural_key,
    int64_t updated_at_us,
    const std::string& plaintext_json) const {
  std::string entity_id = DeterministicUuid(kind, natural_key);
  std::string aad = entity_id + ":" + kind;

  std::array<uint8_t, kSyncKeyLen> key{};
  DeriveKey(passphrase_, salt_, &key);

  std::string nonce_b64;
  std::string cipher_b64;
  EncryptChaCha20Poly1305(key, aad, plaintext_json, &nonce_b64, &cipher_b64);

  base::DictValue env;
  env.Set("id", entity_id);
  env.Set("kind", kind);
  env.Set("seq", 0);
  env.Set("updated_at_us", static_cast<double>(updated_at_us));
  env.Set("deleted", false);
  env.Set("nonce", nonce_b64);
  env.Set("ciphertext", cipher_b64);
  return env;
}

void LumenSyncService::CollectAndPushAllData() {
  status_message_ =
      "Collecting Bookmarks, Preferences, Extensions, Spaces & History...";
  NotifyObservers();

  int64_t now = NowMicros();

  if (IsKindEnabled("bookmark")) {
    bookmarks::BookmarkModel* bm_model =
        BookmarkModelFactory::GetForBrowserContext(profile_);
    if (bm_model && bm_model->loaded()) {
      std::vector<base::DictValue> nodes;
      CollectBookmarkNodes(bm_model->bookmark_bar_node(), "", &nodes);
      CollectBookmarkNodes(bm_model->other_node(), "", &nodes);
      CollectBookmarkNodes(bm_model->mobile_node(), "", &nodes);
      for (auto& node : nodes) {
        const std::string* guid = node.FindString("guid");
        std::string json_str;
        if (guid && base::JSONWriter::Write(node, &json_str)) {
          push_queue_.push_back(
              MakeEncryptedEnvelope("bookmark", *guid, now, json_str));
        }
      }
    }
  }

  PrefService* prefs = profile_->GetPrefs();
  if (prefs && IsKindEnabled("pref")) {
    static constexpr const char* kSyncPrefKeys[] = {
        "homepage",
        "homepage_is_newtabpage",
        "browser.show_home_button",
        "bookmark_bar.show_on_all_tabs",
        "download.prompt_for_download",
        "credentials_enable_service",
        "credentials_enable_autosignin",
    };
    for (const char* key : kSyncPrefKeys) {
      if (const base::Value* val = prefs->GetUserPrefValue(key)) {
        base::DictValue p;
        p.Set("key", key);
        p.Set("value", val->Clone());
        std::string json_str;
        if (base::JSONWriter::Write(p, &json_str)) {
          push_queue_.push_back(
              MakeEncryptedEnvelope("pref", key, now, json_str));
        }
      }
    }
  }

  if (prefs && IsKindEnabled("theme")) {
    base::DictValue theme;
    theme.Set("id", "default-lumen-theme");
    theme.Set("name", "Lumen Theme");
    const std::string& theme_id = prefs->GetString("extensions.theme.id");
    theme.Set("mode", theme_id.empty() ? "system" : theme_id);
    std::string json_str;
    if (base::JSONWriter::Write(theme, &json_str)) {
      push_queue_.push_back(
          MakeEncryptedEnvelope("theme", "default-lumen-theme", now, json_str));
    }
  }

  if (IsKindEnabled("extension")) {
    extensions::ExtensionRegistry* ext_reg =
        extensions::ExtensionRegistry::Get(profile_);
    if (ext_reg) {
      auto add_ext_set = [&](const extensions::ExtensionSet& set, bool enabled) {
        for (const auto& ext : set) {
          if (ext->is_theme()) {
            continue;
          }
          base::DictValue e;
          e.Set("id", ext->id());
          e.Set("name", ext->name());
          e.Set("version", ext->VersionString());
          e.Set("enabled", enabled);
          std::string json_str;
          if (base::JSONWriter::Write(e, &json_str)) {
            push_queue_.push_back(
                MakeEncryptedEnvelope("extension", ext->id(), now, json_str));
          }
        }
      };
      add_ext_set(ext_reg->enabled_extensions(), true);
      add_ext_set(ext_reg->disabled_extensions(), false);
    }
  }

  base::FilePath spaces_path = profile_->GetPath().AppendASCII("LumenSpaces.json");
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](const base::FilePath& path) -> std::string {
            std::string content;
            base::ReadFileToString(path, &content);
            return content;
          },
          spaces_path),
      base::BindOnce(&LumenSyncService::OnSpacesRead,
                     weak_factory_.GetWeakPtr()));
}

void LumenSyncService::OnSpacesRead(std::string spaces_json) {
  int64_t now = NowMicros();
  if (IsKindEnabled("space") && !spaces_json.empty()) {
    auto parsed = base::JSONReader::ReadDict(spaces_json, base::JSON_PARSE_RFC);
    if (parsed) {
      if (const base::ListValue* spaces = parsed->FindList("spaces")) {
        for (const base::Value& s : *spaces) {
          if (!s.is_dict()) {
            continue;
          }
          const std::string* sid = s.GetDict().FindString("id");
          std::string json_str;
          if (sid && base::JSONWriter::Write(s, &json_str)) {
            push_queue_.push_back(
                MakeEncryptedEnvelope("space", *sid, now, json_str));
          }
        }
      }
    }
  }

  if (IsKindEnabled("history")) {
    history::HistoryService* hist = HistoryServiceFactory::GetForProfile(
        profile_, ServiceAccessType::EXPLICIT_ACCESS);
    if (hist) {
      history::QueryOptions opts;
      opts.max_count = 300;
      hist->QueryHistory(std::u16string(), opts,
                         base::BindOnce(&LumenSyncService::OnHistoryQueried,
                                        weak_factory_.GetWeakPtr()),
                         &history_tracker_);
      return;
    }
  }

  PushNextBatch();
}

void LumenSyncService::OnHistoryQueried(history::QueryResults results) {
  int64_t now = NowMicros();
  for (const history::URLResult& row : results) {
    base::DictValue h;
    h.Set("url", row.url().spec());
    h.Set("title", base::UTF16ToUTF8(row.title()));
    h.Set("visit_count", row.visit_count());
    h.Set("typed_count", row.typed_count());
    h.Set("last_visit_us",
          static_cast<double>(
              (row.last_visit() - base::Time::UnixEpoch()).InMicroseconds()));
    std::string json_str;
    if (base::JSONWriter::Write(h, &json_str)) {
      push_queue_.push_back(
          MakeEncryptedEnvelope("history", row.url().spec(), now, json_str));
    }
  }

  PushNextBatch();
}

void LumenSyncService::PushNextBatch() {
  if (push_queue_.empty()) {
    status_ = "idle";
    server_reachable_ = true;
    synced_count_ = static_cast<int>(pulled_in_cycle_ + pushed_in_cycle_);
    last_sync_time_ = base::UTF16ToUTF8(
        base::TimeFormatTimeOfDayWithMilliseconds(base::Time::Now()));
    status_message_ = "Synced " + base::NumberToString(synced_count_) +
                      " items at " + last_sync_time_;
    last_error_.clear();
    SaveStateToDisk();
    NotifyObservers();
    return;
  }

  size_t count = std::min(kPushBatchSize, push_queue_.size());
  status_message_ = "Encrypting & pushing " +
                    base::NumberToString(pushed_in_cycle_ + count) + " items...";
  NotifyObservers();

  base::ListValue batch;
  for (size_t i = 0; i < count; ++i) {
    batch.Append(std::move(push_queue_[i]));
  }
  push_queue_.erase(push_queue_.begin(),
                    push_queue_.begin() + static_cast<ptrdiff_t>(count));

  base::DictValue push_body;
  push_body.Set("device_id", device_id_);
  push_body.Set("items", std::move(batch));

  std::string json_body;
  base::JSONWriter::Write(push_body, &json_body);

  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL(server_url_ + "/api/v1/sync/push");
  request->method = "POST";
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->headers.SetHeader("Authorization", "Bearer " + token_);

  auto push_loader = network::SimpleURLLoader::Create(
      std::move(request), kLumenSyncTrafficAnnotation);
  push_loader->AttachStringForUpload(json_body, "application/json");
  push_loader->SetTimeoutDuration(base::Seconds(15));
  auto* loader_ptr = push_loader.get();
  loader_ptr->DownloadToString(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&LumenSyncService::OnPushBatchComplete,
                     weak_factory_.GetWeakPtr(), std::move(push_loader), count),
      256 * 1024);
}

void LumenSyncService::OnPushBatchComplete(
    std::unique_ptr<network::SimpleURLLoader> loader,
    size_t batch_count,
    std::optional<std::string> response_body) {
  int response_code = 0;
  if (loader->ResponseInfo() && loader->ResponseInfo()->headers) {
    response_code = loader->ResponseInfo()->headers->response_code();
  }
  if (!response_body || response_code < 200 || response_code >= 300) {
    status_ = "offline";
    server_reachable_ = false;
    status_message_ = "Sync push failed";
    last_error_ = "Server returned HTTP " + base::NumberToString(response_code);
    push_queue_.clear();
    NotifyObservers();
    return;
  }

  pushed_in_cycle_ += batch_count;
  auto parsed = base::JSONReader::ReadDict(*response_body, base::JSON_PARSE_RFC);
  if (parsed) {
    if (std::optional<int> seq = parsed->FindInt("latest_seq")) {
      last_seq_ = *seq;
    }
  }

  PushNextBatch();
}

void LumenSyncService::SetToggle(const std::string& kind, bool enabled) {
  toggles_.Set(kind, enabled);
  SaveStateToDisk();
  NotifyObservers();
}

void LumenSyncService::Disconnect() {
  health_timer_.Stop();
  connected_ = false;
  server_reachable_ = false;
  status_ = "disconnected";
  status_message_.clear();
  synced_count_ = 0;
  token_.clear();
  user_id_.clear();
  device_id_.clear();
  salt_.clear();
  passphrase_.clear();
  last_seq_ = 0;
  last_error_.clear();
  SaveStateToDisk();
  NotifyObservers();
}

void LumenSyncService::LoadStateFromDisk() {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](const base::FilePath& path) -> std::string {
            std::string content;
            base::ReadFileToString(path, &content);
            return content;
          },
          state_path_),
      base::BindOnce(
          [](base::WeakPtr<LumenSyncService> self, std::string content) {
            if (!self || content.empty()) {
              return;
            }
            auto parsed =
                base::JSONReader::ReadDict(content, base::JSON_PARSE_RFC);
            if (!parsed) {
              return;
            }
            self->connected_ = parsed->FindBool("connected").value_or(false);
            if (const std::string* s = parsed->FindString("server_url"))
              self->server_url_ = *s;
            if (const std::string* u = parsed->FindString("username"))
              self->username_ = *u;
            if (const std::string* d = parsed->FindString("device_name"))
              self->device_name_ = *d;
            if (const std::string* uid = parsed->FindString("user_id"))
              self->user_id_ = *uid;
            if (const std::string* did = parsed->FindString("device_id"))
              self->device_id_ = *did;
            if (const std::string* tok = parsed->FindString("token"))
              self->token_ = *tok;
            if (const std::string* slt = parsed->FindString("salt"))
              self->salt_ = *slt;
            if (const std::string* lst = parsed->FindString("last_sync_time"))
              self->last_sync_time_ = *lst;
            if (std::optional<int> cnt = parsed->FindInt("synced_count"))
              self->synced_count_ = *cnt;
            if (std::optional<int> seq = parsed->FindInt("last_seq"))
              self->last_seq_ = *seq;
            if (const base::DictValue* t = parsed->FindDict("toggles")) {
              self->toggles_ = t->Clone();
            }
            self->status_ = self->connected_ ? "idle" : "disconnected";
            if (self->connected_ && !self->last_sync_time_.empty()) {
              self->status_message_ =
                  "Synced " + base::NumberToString(self->synced_count_) +
                  " items at " + self->last_sync_time_;
            }
            self->NotifyObservers();
            self->StartHealthTimerIfConnected();
          },
          weak_factory_.GetWeakPtr()));
}

void LumenSyncService::SaveStateToDisk() const {
  base::DictValue dict;
  dict.Set("connected", connected_);
  dict.Set("server_url", server_url_);
  dict.Set("username", username_);
  dict.Set("device_name", device_name_);
  dict.Set("user_id", user_id_);
  dict.Set("device_id", device_id_);
  dict.Set("token", token_);
  dict.Set("salt", salt_);
  dict.Set("last_sync_time", last_sync_time_);
  dict.Set("synced_count", synced_count_);
  dict.Set("last_seq", static_cast<int>(last_seq_));
  dict.Set("toggles", toggles_.Clone());

  std::string json_out;
  if (base::JSONWriter::Write(dict, &json_out)) {
    base::ThreadPool::PostTask(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
        base::BindOnce(
            [](const base::FilePath& path, std::string data) {
              base::WriteFile(path, data);
            },
            state_path_, std::move(json_out)));
  }
}

base::DictValue LumenSyncService::BuildStatusDict() const {
  base::DictValue dict;
  dict.Set("connected", connected_);
  dict.Set("serverReachable", server_reachable_);
  dict.Set("status", status_);
  dict.Set("serverUrl", server_url_);
  dict.Set("username", username_);
  dict.Set("deviceName", device_name_);
  dict.Set("deviceId", device_id_);
  dict.Set("syncedCount", synced_count_);
  dict.Set("lastSyncTime", last_sync_time_);
  dict.Set("statusMessage", status_message_);
  dict.Set("lastError", last_error_);
  dict.Set("testMessage", test_message_);
  dict.Set("toggles", toggles_.Clone());
  return dict;
}

}  // namespace kestrel
