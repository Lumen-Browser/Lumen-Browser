// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_adblock_engine.h"

#include <array>
#include <cstdint>
#include <string_view>

#include "base/base_paths.h"
#include "base/compiler_specific.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/path_service.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/values.h"

namespace lumen {

namespace {

const char* ResourceTypeToString(blink::mojom::ResourceType type) {
  switch (type) {
    case blink::mojom::ResourceType::kScript:
    case blink::mojom::ResourceType::kWorker:
    case blink::mojom::ResourceType::kSharedWorker:
    case blink::mojom::ResourceType::kServiceWorker:
      return "script";
    case blink::mojom::ResourceType::kImage:
    case blink::mojom::ResourceType::kFavicon:
      return "image";
    case blink::mojom::ResourceType::kStylesheet:
      return "stylesheet";
    case blink::mojom::ResourceType::kXhr:
    case blink::mojom::ResourceType::kPrefetch:
      return "xmlhttprequest";
    case blink::mojom::ResourceType::kSubFrame:
      return "sub_frame";
    case blink::mojom::ResourceType::kPing:
    case blink::mojom::ResourceType::kCspReport:
      return "ping";
    case blink::mojom::ResourceType::kFontResource:
      return "font";
    case blink::mojom::ResourceType::kMedia:
      return "media";
    case blink::mojom::ResourceType::kMainFrame:
      return "main_frame";
    default:
      return "other";
  }
}

AdblockCategory ClassifyBlockedUrl(const GURL& url,
                                     blink::mojom::ResourceType type,
                                     AdblockLevel level) {
  if (type == blink::mojom::ResourceType::kPing ||
      type == blink::mojom::ResourceType::kCspReport) {
    return AdblockCategory::kTracker;
  }
  const std::string& spec = url.spec();
  if (spec.find("analytics") != std::string::npos ||
      spec.find("telemetry") != std::string::npos ||
      spec.find("pixel") != std::string::npos ||
      spec.find("track") != std::string::npos ||
      spec.find("beacon") != std::string::npos ||
      spec.find("metrics") != std::string::npos) {
    return AdblockCategory::kTracker;
  }
  if (level == AdblockLevel::kStrict &&
      (spec.find("consent") != std::string::npos ||
       spec.find("cookie") != std::string::npos)) {
    return AdblockCategory::kAnnoyance;
  }
  return AdblockCategory::kAd;
}

LumenAdblockRustEngine* LoadDatFile(const base::FilePath& path) {
  std::string bytes;
  if (path.empty() || !base::ReadFileToString(path, &bytes) || bytes.empty()) {
    return nullptr;
  }
  return lumen_adblock_engine_deserialize(
      reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

base::FilePath ResolveDatPath(const base::FilePath& profile_adblock_dir,
                              const char* filename) {
  if (!profile_adblock_dir.empty()) {
    base::FilePath p = profile_adblock_dir.AppendASCII(filename);
    if (base::PathExists(p)) {
      return p;
    }
  }
  base::FilePath exe_dir;
  if (base::PathService::Get(base::DIR_EXE, &exe_dir)) {
    // Lumen.app/Contents/MacOS/../Resources/adblock/<filename>
    base::FilePath bundle_res =
        exe_dir.DirName().AppendASCII("Resources").AppendASCII("adblock").AppendASCII(filename);
    if (base::PathExists(bundle_res)) {
      return bundle_res;
    }
  }
  base::FilePath dev_path(
      FILE_PATH_LITERAL("/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists"));
  dev_path = dev_path.AppendASCII(filename);
  if (base::PathExists(dev_path)) {
    return dev_path;
  }
  return base::FilePath();
}

constexpr auto kTrackingQueryParams = std::to_array<const char*>({
    "utm_source",   "utm_medium",   "utm_campaign", "utm_term",
    "utm_content",  "utm_id",       "fbclid",       "gclid",
    "dclid",        "gbraid",       "wbraid",       "msclkid",
    "mc_cid",       "mc_eid",       "igshid",       "_hsenc",
    "_hsmi",        "mkt_tok",      "yclid",        "wickedid",
    "oly_enc_id",   "oly_anon_id",  "vero_id",      "hsCtaTracking",
});

}  // namespace

LumenAdblockEngine::LumenAdblockEngine() = default;

LumenAdblockEngine::~LumenAdblockEngine() {
  if (moderate_engine_) {
    lumen_adblock_engine_destroy(moderate_engine_);
    moderate_engine_ = nullptr;
  }
  if (strict_engine_) {
    lumen_adblock_engine_destroy(strict_engine_);
    strict_engine_ = nullptr;
  }
  if (custom_engine_) {
    lumen_adblock_engine_destroy(custom_engine_);
    custom_engine_ = nullptr;
  }
}

// static
scoped_refptr<LumenAdblockEngine> LumenAdblockEngine::LoadAndCompile(
    const base::FilePath& profile_adblock_dir,
    const std::vector<std::string>& custom_filters) {
  auto engine = base::WrapRefCounted(new LumenAdblockEngine());
  engine->moderate_engine_ =
      LoadDatFile(ResolveDatPath(profile_adblock_dir, "moderate.dat"));
  engine->strict_engine_ =
      LoadDatFile(ResolveDatPath(profile_adblock_dir, "strict.dat"));

  if (!custom_filters.empty()) {
    std::string joined = base::JoinString(custom_filters, "\n");
    engine->custom_engine_ =
        lumen_adblock_engine_create(joined.data(), joined.size());
  }
  return engine;
}

// static
scoped_refptr<LumenAdblockEngine> LumenAdblockEngine::CompileFromRawAndCache(
    const std::string& moderate_rules,
    const std::string& strict_rules,
    const std::vector<std::string>& custom_filters,
    const base::FilePath& out_dir) {
  auto engine = base::WrapRefCounted(new LumenAdblockEngine());
  if (!moderate_rules.empty()) {
    engine->moderate_engine_ = lumen_adblock_engine_create(
        moderate_rules.data(), moderate_rules.size());
  }
  if (!strict_rules.empty()) {
    engine->strict_engine_ =
        lumen_adblock_engine_create(strict_rules.data(), strict_rules.size());
  }
  if (!custom_filters.empty()) {
    std::string joined = base::JoinString(custom_filters, "\n");
    engine->custom_engine_ =
        lumen_adblock_engine_create(joined.data(), joined.size());
  }

  if (!out_dir.empty() && base::CreateDirectory(out_dir)) {
    auto write_dat = [&](LumenAdblockRustEngine* eng, const char* name) {
      if (!eng) {
        return;
      }
      size_t len = 0;
      uint8_t* bytes = lumen_adblock_engine_serialize(eng, &len);
      if (bytes && len > 0) {
        base::WriteFile(out_dir.AppendASCII(name),
                        UNSAFE_BUFFERS(base::span<const uint8_t>(bytes, len)));
        lumen_adblock_free_bytes(bytes, len);
      }
    };
    write_dat(engine->moderate_engine_, "moderate.dat");
    write_dat(engine->strict_engine_, "strict.dat");
  }
  return engine;
}

LumenAdblockRustEngine* LumenAdblockEngine::EngineForLevel(
    AdblockLevel level) const {
  if (level == AdblockLevel::kStrict && strict_engine_) {
    return strict_engine_;
  }
  if (level != AdblockLevel::kNoRestriction) {
    return moderate_engine_;
  }
  return nullptr;
}

AdblockMatchResult LumenAdblockEngine::MatchNetwork(
    const GURL& request_url,
    const GURL& initiator_url,
    blink::mojom::ResourceType resource_type,
    AdblockLevel level) const {
  AdblockMatchResult result;
  if (level == AdblockLevel::kNoRestriction || !request_url.is_valid()) {
    return result;
  }

  const std::string& url_str = request_url.spec();
  const std::string source_str =
      initiator_url.is_valid() ? initiator_url.spec() : url_str;
  const char* rtype = ResourceTypeToString(resource_type);

  // Check user custom rules first (so custom @@exceptions take precedence).
  if (custom_engine_) {
    char* redirect = nullptr;
    char* exception = nullptr;
    bool matched = lumen_adblock_check_network(
        custom_engine_, url_str.c_str(), source_str.c_str(), rtype, &redirect,
        &exception);
    bool has_exception = (exception != nullptr);
    if (redirect) {
      result.redirect_data_uri = redirect;
      lumen_adblock_free_string(redirect);
    }
    if (exception) {
      lumen_adblock_free_string(exception);
    }
    if (has_exception) {
      return result;
    }
    if (matched) {
      result.blocked = true;
      result.category = ClassifyBlockedUrl(request_url, resource_type, level);
      return result;
    }
  }

  LumenAdblockRustEngine* eng = EngineForLevel(level);
  if (!eng) {
    return result;
  }

  char* redirect = nullptr;
  char* exception = nullptr;
  bool matched = lumen_adblock_check_network(
      eng, url_str.c_str(), source_str.c_str(), rtype, &redirect, &exception);
  if (redirect) {
    result.redirect_data_uri = redirect;
    lumen_adblock_free_string(redirect);
  }
  if (exception) {
    lumen_adblock_free_string(exception);
  }
  if (matched) {
    result.blocked = true;
    result.category = ClassifyBlockedUrl(request_url, resource_type, level);
  }
  return result;
}

// static
std::optional<GURL> LumenAdblockEngine::StripTrackingParams(
    const GURL& url,
    AdblockLevel level) {
  if (level == AdblockLevel::kNoRestriction || !url.is_valid() ||
      !url.has_query()) {
    return std::nullopt;
  }

  std::string_view query = url.query();
  std::vector<std::string_view> kept_params;
  bool changed = false;

  for (std::string_view pair : base::SplitStringPiece(
           query, "&", base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    size_t eq = pair.find('=');
    std::string_view key =
        eq == std::string_view::npos ? pair : pair.substr(0, eq);
    bool is_tracker = false;
    for (const char* param : kTrackingQueryParams) {
      if (base::EqualsCaseInsensitiveASCII(key, param)) {
        is_tracker = true;
        break;
      }
    }
    if (is_tracker) {
      changed = true;
    } else {
      kept_params.push_back(pair);
    }
  }

  if (!changed) {
    return std::nullopt;
  }

  std::string new_query = base::JoinString(kept_params, "&");
  GURL::Replacements replacements;
  if (new_query.empty()) {
    replacements.ClearQuery();
  } else {
    replacements.SetQueryStr(new_query);
  }
  return url.ReplaceComponents(replacements);
}

AdblockCosmeticResult LumenAdblockEngine::GetCosmeticResources(
    const GURL& page_url,
    AdblockLevel level) const {
  AdblockCosmeticResult out;
  if (level == AdblockLevel::kNoRestriction || !page_url.is_valid()) {
    return out;
  }

  std::vector<std::string> selectors;
  auto collect = [&](LumenAdblockRustEngine* eng) {
    if (!eng) {
      return;
    }
    char* json_ptr =
        lumen_adblock_cosmetic_resources(eng, page_url.spec().c_str());
    if (!json_ptr) {
      return;
    }
    std::optional<base::Value> parsed = base::JSONReader::Read(
        std::string_view(json_ptr), base::JSON_PARSE_CHROMIUM_EXTENSIONS);
    lumen_adblock_free_string(json_ptr);
    if (!parsed || !parsed->is_dict()) {
      return;
    }
    const base::DictValue& dict = parsed->GetDict();
    if (const base::ListValue* list = dict.FindList("hide_selectors")) {
      for (const base::Value& v : *list) {
        if (v.is_string() && !v.GetString().empty()) {
          selectors.push_back(v.GetString());
        }
      }
    }
    if (const std::string* script = dict.FindString("injected_script")) {
      if (!script->empty()) {
        out.script += *script;
        out.script.push_back('\n');
      }
    }
  };

  collect(EngineForLevel(level));
  collect(custom_engine_);

  if (!selectors.empty()) {
    // Chunk selectors to avoid oversized single CSS rules.
    constexpr size_t kChunkSize = 500;
    for (size_t i = 0; i < selectors.size(); i += kChunkSize) {
      size_t end = std::min(selectors.size(), i + kChunkSize);
      std::vector<std::string_view> chunk;
      chunk.reserve(end - i);
      for (size_t j = i; j < end; ++j) {
        chunk.push_back(selectors[j]);
      }
      out.css += base::JoinString(chunk, ", ");
      out.css += " { display: none !important; }\n";
    }
  }
  return out;
}

}  // namespace lumen
