// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md

#include <catch_amalgamated.hpp>

#include <cstring>
#include <string>

#include "og_brawler.h"

TEST_CASE("OgbCapi.AbiVersionIsZero", "[ogb]")
{
	CHECK(ogb_abi_version() == 0u);
}

TEST_CASE("OgbCapi.BackendTokenIsUnrealsJoltToken", "[ogb]")
{
	char token[64] = {};
	const uint32_t length = ogb_backend_token(token, sizeof(token));
	CHECK(length == std::strlen(token));
	CHECK(std::string(token) == "jolt:da3fb8fcd6728b59");
}

TEST_CASE("OgbCapi.BackendTokenTruncatesToCapacity", "[ogb]")
{
	char token[6] = { 'x', 'x', 'x', 'x', 'x', 'x' };
	CHECK(ogb_backend_token(token, sizeof(token)) == 21u);
	CHECK(std::string(token) == "jolt:");
	CHECK(ogb_backend_token(nullptr, 0u) == 21u);
}
