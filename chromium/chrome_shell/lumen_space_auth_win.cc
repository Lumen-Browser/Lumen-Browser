// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_space_auth.h"

#include <windows.h>
#include <objbase.h>
#include <wincred.h>

#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/string_util_win.h"
#include "base/task/thread_pool.h"

namespace lumen {

namespace {

bool PromptWindowsCredentialsOnWorker(std::u16string space_name) {
  const std::wstring caption = L"Lumen";
  const std::wstring message =
      L"Unlock \"" + base::AsWString(space_name) + L"\"";

  CREDUI_INFOW cui = {};
  cui.cbSize = sizeof(cui);
  cui.hwndParent = nullptr;
  cui.pszMessageText = message.c_str();
  cui.pszCaptionText = caption.c_str();
  cui.hbmBanner = nullptr;

  ULONG auth_package = 0;
  LPVOID cred_buffer = nullptr;
  ULONG cred_buffer_size = 0;
  BOOL save = FALSE;
  const DWORD err = ::CredUIPromptForWindowsCredentialsW(
      &cui, 0, &auth_package, nullptr, 0, &cred_buffer, &cred_buffer_size,
      &save, CREDUIWIN_ENUMERATE_CURRENT_USER);
  if (cred_buffer) {
    ::SecureZeroMemory(cred_buffer, cred_buffer_size);
    ::CoTaskMemFree(cred_buffer);
  }
  return err == ERROR_SUCCESS;
}

}  // namespace

void AuthenticateSpaceWithDevice(const std::u16string& space_name,
                                 base::OnceCallback<void(bool)> callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&PromptWindowsCredentialsOnWorker, space_name),
      std::move(callback));
}

}  // namespace lumen
