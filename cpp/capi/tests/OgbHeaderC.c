// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md

#ifdef __cplusplus
#error "OgbHeaderC.c compiles og_brawler.h as C"
#endif

#include "og_brawler.h"

#include <stddef.h>

_Static_assert(offsetof(ogb_pose, world) == 40u, "ogb_pose::world starts at byte 40 in C");
_Static_assert(offsetof(ogb_counters, frames) == 8u, "ogb_counters::frames starts at byte 8 in C");
_Static_assert(offsetof(ogb_peer_config, spawn_points) == 84u, "ogb_peer_config::spawn_points starts at byte 84 in C");

int ogbHeaderCompilesAsC(void)
{
	ogb_peer_config config;
	ogb_pose pose;
	if (ogb_peer_config_init(&config, OGB_ROLE_AUTHORITY) != OGB_OK)
		return 0;
	pose.sim_id = 0u;
	return config.struct_size == (uint32_t)sizeof(ogb_peer_config) && sizeof(pose) == 64u && ogb_abi_version() == OGB_ABI_VERSION;
}
