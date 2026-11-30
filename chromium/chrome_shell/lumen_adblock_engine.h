// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_ENGINE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_ENGINE_H_

#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr_exclusion.h"
#include "base/memory/ref_counted.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_ffi.h"
#include "third_party/blink/public/mojom/loader/resource_load_info.mojom-shared.h"
#include "url/gurl.h"

namespace lumen {

enum class AdblockLevel : int {
  kNoRestriction = 0,
  kModerate = 1,
  kStrict = 2,
};

enum class AdblockCategory : int {
  kAd = 0,
  kTracker = 1,
  kAnnoyance = 2,
};

struct AdblockMatchResult {
  bool blocked = false;
  AdblockCategory category = AdblockCategory::kAd;
  std::string redirect_data_uri;
};

struct AdblockCosmeticResult {
  std::string css;
  std::string script;
};

// Thread-safe wrapper around Brave's adblock-rust Engine (via FFI),
// supporting precompiled .dat snapshots, custom user rules, tracking param
// stripping, cosmetic CSS, and scriptlets across 3 protection levels.
class LumenAdblockEngine : public base::RefCountedThreadSafe<LumenAdblockEngine> {
 public:
  // Loads moderate.dat & strict.dat from disk (profile dir -> app bundle ->
  // dev fallback) and compiles optional user custom filters.
  static scoped_refptr<LumenAdblockEngine> LoadAndCompile(
      const base::FilePath& profile_adblock_dir,
      const std::vector<std::string>& custom_filters);

  // Compiles moderate & strict engines from raw filter list text and writes
  // moderate.dat & strict.dat into `out_dir`.
  static scoped_refptr<LumenAdblockEngine> CompileFromRawAndCache(
      const std::string& moderate_rules,
      const std::string& strict_rules,
      const std::vector<std::string>& custom_filters,
      const base::FilePath& out_dir);

  AdblockMatchResult MatchNetwork(
      const GURL& request_url,
      const GURL& initiator_url,
      blink::mojom::ResourceType resource_type,
      AdblockLevel level) const;

  static std::optional<GURL> StripTrackingParams(const GURL& url,
                                                 AdblockLevel level);

  AdblockCosmeticResult GetCosmeticResources(const GURL& page_url,
                                             AdblockLevel level) const;

 private:
  friend class base::RefCountedThreadSafe<LumenAdblockEngine>;

  LumenAdblockEngine();
  ~LumenAdblockEngine();

  LumenAdblockRustEngine* EngineForLevel(AdblockLevel level) const;

  RAW_PTR_EXCLUSION LumenAdblockRustEngine* moderate_engine_ = nullptr;
  RAW_PTR_EXCLUSION LumenAdblockRustEngine* strict_engine_ = nullptr;
  RAW_PTR_EXCLUSION LumenAdblockRustEngine* custom_engine_ = nullptr;
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_ENGINE_H_
