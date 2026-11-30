// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md

#if defined(_MSC_VER) && !defined(__clang__)
#if !defined(_M_FP_PRECISE) || defined(_M_FP_CONTRACT) || defined(_M_FP_FAST) || defined(_M_FP_STRICT)
#error "og_brawler_capi must compile with /fp:precise and nothing else, as Unreal's FPSemantics = Precise does"
#endif
#endif
#if defined(__AVX__) || defined(__AVX2__) || defined(__AVX512F__)
#error "og_brawler_capi must compile with no /arch flag, as Unreal's modules do (no MinCpuArchX64)"
#endif
#if !defined(NDEBUG)
#error "og_brawler_capi builds as Release only (NDEBUG): Jolt's class layouts follow NDEBUG, and Rust links the release CRT"
#endif

#include "og_brawler.h"

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "OGSimSession/SessionRuntime.h"
#include "OGSimulationJolt/JoltDeterminismFingerprint.h"
#include "OGSimulationJolt/JoltRuntime.h"

#if defined(JPH_USE_AVX) || defined(JPH_USE_AVX2) || defined(JPH_USE_AVX512) || defined(JPH_USE_FMADD)
#error "Jolt is configured for AVX or FMA here; Unreal's Jolt is not"
#endif

static_assert(OGB_ABI_VERSION == 0u, "og_brawler.h is ABI version 0 until task 4 fixes the version 0 surface");

namespace
{

struct BackendToken
{
	char text[32];
	uint32_t length;
};

BackendToken computeBackendToken()
{
	JoltRuntime& runtime = JoltRuntime::acquire(nullptr);
	const uint64_t value = determinismFingerprint(runtime).value();
	JoltRuntime::release();

	BackendToken token{};
	const int written = std::snprintf(token.text, sizeof(token.text), "jolt:%016" PRIx64, value);
	token.length = written > 0 ? static_cast<uint32_t>(written) : 0u;
	return token;
}

const BackendToken& backendToken()
{
	static const BackendToken token = computeBackendToken();
	return token;
}

} // namespace

extern "C" uint32_t ogb_abi_version(void)
{
	return OGB_ABI_VERSION;
}

extern "C" uint32_t ogb_backend_token(char* out, uint32_t capacity)
{
	const BackendToken& token = backendToken();
	if (out != nullptr && capacity > 0u)
	{
		const uint32_t copied = token.length < capacity - 1u ? token.length : capacity - 1u;
		std::memcpy(out, token.text, copied);
		out[copied] = '\0';
	}
	return token.length;
}
