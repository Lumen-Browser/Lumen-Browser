// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_QUICK_SEARCH_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_QUICK_SEARCH_H_

class BrowserWindowInterface;

namespace lumen {

// Spotlight-style quick search / URL bar popup triggered by Cmd+K / Ctrl+K.
class LumenQuickSearchDialog {
 public:
  static void Toggle(BrowserWindowInterface* browser);
  static void Close();
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_QUICK_SEARCH_H_
