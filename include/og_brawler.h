#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OGB_ABI_VERSION 0u

uint32_t ogb_abi_version(void);

uint32_t ogb_backend_token(char* out, uint32_t capacity);

#ifdef __cplusplus
}
#endif
