// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACE_AUTH_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACE_AUTH_H_

#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_types.h"

class BrowserWindowInterface;

namespace lumen {

// Generates a random hex salt for hashing a space password.
std::string GenerateSpacePasswordSalt();

// Computes a salted SHA-256 hex digest for |password|.
std::string HashSpacePassword(const std::string& salt,
                              std::u16string_view password);

// Returns true if |password| matches |space.password_hash|.
bool VerifySpacePassword(const LumenSpace& space,
                         std::u16string_view password);

// Prompts the user via OS device authentication (e.g. macOS Touch ID /
// system password) to unlock |space_name|.
void AuthenticateSpaceWithDevice(const std::u16string& space_name,
                                 base::OnceCallback<void(bool)> callback);

// Shows a full-content-area lock screen in |browser| prompting to unlock
// |space|. Invokes |callback| with true once unlocked, or false if dismissed.
void ShowSpaceLockScreen(BrowserWindowInterface* browser,
                         const LumenSpace& space,
                         base::OnceCallback<void(bool)> callback);

// Dismisses any active Space lock screen in |browser| without unlocking.
void DismissSpaceLockScreen(BrowserWindowInterface* browser);

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACE_AUTH_H_
