// Copyright 2026 Lumen Browser Authors.

#include "chrome/browser/ui/kestrel_shell/lumen_noise_overlay.h"

#include <algorithm>
#include <cstdint>

#include "base/no_destructor.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkMatrix.h"
#include "third_party/skia/include/core/SkTileMode.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"

namespace lumen {

namespace {

sk_sp<cc::PaintShader> GetNoiseShader(int intensity) {
  static int cached_intensity = -1;
  static base::NoDestructor<sk_sp<cc::PaintShader>> cached_shader;

  if (*cached_shader && cached_intensity == intensity) {
    return *cached_shader;
  }

  constexpr int kSize = 128;
  SkBitmap bitmap;
  bitmap.allocN32Pixels(kSize, kSize);

  const uint8_t max_alpha =
      static_cast<uint8_t>(std::clamp(intensity, 0, 100) * 85 / 100);
  uint32_t seed = 0x9E3779B9u;

  for (int y = 0; y < kSize; ++y) {
    for (int x = 0; x < kSize; ++x) {
      seed ^= seed << 13;
      seed ^= seed >> 17;
      seed ^= seed << 5;
      // Arc-style organic film grain: crisp light/dark specks with subtle
      // contrast variation.
      const uint8_t luma = (seed & 1) ? 245 : 10;
      const uint32_t r = (seed >> 8) & 0xFF;
      const uint8_t alpha =
          static_cast<uint8_t>((r * r * max_alpha) / (255 * 255));
      *bitmap.getAddr32(x, y) = SkPreMultiplyARGB(alpha, luma, luma, luma);
    }
  }
  bitmap.setImmutable();

  *cached_shader = cc::PaintShader::MakeImage(
      cc::PaintImage::CreateFromBitmap(std::move(bitmap)),
      SkTileMode::kRepeat, SkTileMode::kRepeat, nullptr);
  cached_intensity = intensity;
  return *cached_shader;
}

}  // namespace

void PaintSubtleNoise(gfx::Canvas* canvas,
                      const gfx::Rect& bounds,
                      Profile* profile,
                      SkScalar corner_radius) {
  if (!canvas || bounds.IsEmpty() || !profile) {
    return;
  }
  PrefService* prefs = profile->GetPrefs();
  if (!prefs || !prefs->GetBoolean(prefs::kLumenSubtleNoise)) {
    return;
  }
  const int intensity =
      std::clamp(prefs->GetInteger(prefs::kLumenSubtleNoiseIntensity), 0, 100);
  if (intensity <= 0) {
    return;
  }

  sk_sp<cc::PaintShader> shader = GetNoiseShader(intensity);
  if (!shader) {
    return;
  }

  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setShader(std::move(shader));
  if (corner_radius > 0.0f) {
    canvas->DrawRoundRect(gfx::RectF(bounds), corner_radius, flags);
  } else {
    canvas->DrawRect(bounds, flags);
  }
}

}  // namespace lumen
