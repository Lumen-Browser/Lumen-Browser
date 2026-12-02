// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <utility>

#include "chrome/browser/ui/kestrel_shell/lumen_space_auth.h"

namespace lumen {

void AuthenticateSpaceWithDevice(const std::u16string& space_name,
                                 base::OnceCallback<void(bool)> callback) {
  std::move(callback).Run(false);
}

}  // namespace lumen
