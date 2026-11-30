// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_FFI_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_FFI_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LumenAdblockRustEngine LumenAdblockRustEngine;

LumenAdblockRustEngine* lumen_adblock_engine_create(const char* rules_utf8,
                                                    size_t len);
LumenAdblockRustEngine* lumen_adblock_engine_deserialize(const uint8_t* data,
                                                         size_t len);
uint8_t* lumen_adblock_engine_serialize(const LumenAdblockRustEngine* engine,
                                        size_t* out_len);
void lumen_adblock_engine_destroy(LumenAdblockRustEngine* engine);

// Checks a network request. Caller must free non-null *out_redirect /
// *out_exception with lumen_adblock_free_string().
bool lumen_adblock_check_network(const LumenAdblockRustEngine* engine,
                                 const char* url,
                                 const char* source_url,
                                 const char* resource_type,
                                 char** out_redirect,
                                 char** out_exception);

// Returns JSON: {"hide_selectors":[...],"injected_script":"...","generichide":bool}
// Caller must free with lumen_adblock_free_string().
char* lumen_adblock_cosmetic_resources(const LumenAdblockRustEngine* engine,
                                       const char* url);

void lumen_adblock_free_string(char* s);
void lumen_adblock_free_bytes(uint8_t* data, size_t len);

#ifdef __cplusplus
}
#endif

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_FFI_H_
