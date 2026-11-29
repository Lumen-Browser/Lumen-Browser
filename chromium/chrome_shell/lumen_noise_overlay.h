// Copyright 2026 Lumen Browser Authors.
// Cached subtle film-grain noise shader for tab strip, top bar, and omnibox.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_NOISE_OVERLAY_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_NOISE_OVERLAY_H_

#include "third_party/skia/include/core/SkScalar.h"

class Profile;

namespace gfx {
class Canvas;
class Rect;
}  // namespace gfx

namespace lumen {

void PaintSubtleNoise(gfx::Canvas* canvas,
                      const gfx::Rect& bounds,
                      Profile* profile,
                      SkScalar corner_radius = 0.0f);

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_NOISE_OVERLAY_H_
