// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#import <LocalAuthentication/LocalAuthentication.h>

#include <utility>

#include "base/functional/bind.h"
#include "base/strings/sys_string_conversions.h"
#include "chrome/browser/ui/kestrel_shell/lumen_space_auth.h"
#include "content/public/browser/browser_thread.h"

namespace lumen {

void AuthenticateSpaceWithDevice(const std::u16string& space_name,
                                 base::OnceCallback<void(bool)> callback) {
  LAContext* context = [[LAContext alloc] init];
  NSError* auth_error = nil;
  if (![context canEvaluatePolicy:LAPolicyDeviceOwnerAuthentication
                            error:&auth_error]) {
    std::move(callback).Run(false);
    return;
  }

  NSString* reason = base::SysUTF16ToNSString(
      u"unlock the \"" + space_name + u"\" Space in Lumen");
  auto task_runner = content::GetUIThreadTaskRunner({});
  __block base::OnceCallback<void(bool)> cb = std::move(callback);
  [context evaluatePolicy:LAPolicyDeviceOwnerAuthentication
          localizedReason:reason
                    reply:^(BOOL success, NSError* error) {
                      task_runner->PostTask(
                          FROM_HERE,
                          base::BindOnce(std::move(cb), success == YES));
                    }];
}

}  // namespace lumen
