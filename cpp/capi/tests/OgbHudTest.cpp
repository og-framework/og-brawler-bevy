// SPDX-License-Identifier: BUSL-1.1
// docs/OgbHud-rationale.md

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../OgbHud.h"
#include "OgbCapiTestKit.h"
#include "og_brawler.h"

namespace
{
using namespace ogbCapiTest;

constexpr float kFixedAdvancePixels = 7.f;
constexpr float kFixedLineHeightPixels = 13.f;

struct FixedMeasureContext
{
	float extraWidth = 0.f;
	float overrideWidth = 0.f;
	bool override = false;
	std::uint32_t calls = 0u;
	std::vector<std::string> texts;
};

void fixedAdvance(void* ctx, const char* text, std::uint32_t len, std::uint32_t, float scale, float out[2])
{
	FixedMeasureContext& self = *static_cast<FixedMeasureContext*>(ctx);
	++self.calls;
	self.texts.emplace_back(text, len);
	out[0] = static_cast<float>(len) * kFixedAdvancePixels * scale + self.extraWidth;
	out[1] = kFixedLineHeightPixels * scale;
	if (self.override)
		out[0] = self.overrideWidth;
}

struct FixedAdvanceMeasure
{
	glm::vec2 size(std::string_view text, std::uint32_t, float scale) const
	{
		return glm::vec2(static_cast<float>(text.size()) * kFixedAdvancePixels * scale, kFixedLineHeightPixels * scale);
	}
};

struct PinnedState
{
	const char* name;
	std::size_t commands;
	std::uint64_t listHash;
};

constexpr PinnedState kPinnedStates[] = {
	{ "OnePlayer", 11u, 0x0ae82cd2223926ebull },
	{ "TwoLocalPlayers", 11u, 0x7e25d3647bdb81afull },
	{ "CapNotice", 17u, 0x2eb665be7559e8faull },
	{ "SessionFullNotice", 15u, 0xe6c92550a277c4c8ull },
	{ "LegendOpenScaled", 27u, 0xc8184210d862903cull },
};

ogb_hud_row rowOf(std::uint32_t id, std::uint32_t score, bool isDead, std::uint32_t ticks, float r, float g, float b)
{
	ogb_hud_row row{};
	row.sim_id = id;
	row.score = score;
	row.is_dead = isDead ? 1u : 0u;
	row.ticks_until_respawn = ticks;
	row.swatch[0] = r;
	row.swatch[1] = g;
	row.swatch[2] = b;
	return row;
}

std::string hudString(std::uint32_t which)
{
	const char* text = nullptr;
	std::uint32_t length = 0u;
	REQUIRE(ogb_hud_string(which, &text, &length) == OGB_OK);
	return std::string(text, length);
}

struct ScriptedState
{
	const char* name = "";
	std::vector<ogb_hud_row> rows;
	std::string notice;
	std::string hint;
	ogb_match_hud raw{};

	const ogb_match_hud& resolved()
	{
		raw.rows = rows.empty() ? nullptr : rows.data();
		raw.row_count = static_cast<std::uint32_t>(rows.size());
		raw.notice = (raw.flags & OGB_HUD_NOTICE) != 0u ? notice.data() : nullptr;
		raw.notice_length = (raw.flags & OGB_HUD_NOTICE) != 0u ? static_cast<std::uint32_t>(notice.size()) : 0u;
		raw.hint = (raw.flags & OGB_HUD_COOP_HINT) != 0u ? hint.data() : nullptr;
		raw.hint_length = (raw.flags & OGB_HUD_COOP_HINT) != 0u ? static_cast<std::uint32_t>(hint.size()) : 0u;
		return raw;
	}
};

std::vector<ScriptedState> scriptedStates()
{
	std::vector<ScriptedState> states;

	ScriptedState onePlayer;
	onePlayer.name = "OnePlayer";
	REQUIRE(ogb_match_hud_init(&onePlayer.raw) == OGB_OK);
	onePlayer.raw.canvas_width = 1280.f;
	onePlayer.raw.canvas_height = 720.f;
	onePlayer.raw.flags = OGB_HUD_SCOREBOARD | OGB_HUD_CONTROLS | OGB_HUD_COOP_HINT;
	onePlayer.rows.push_back(rowOf(1u, 0u, false, 0u, 0.9f, 0.25f, 0.2f));
	onePlayer.hint = hudString(OGB_HUD_STRING_LOCAL_COOP_HINT);
	states.push_back(onePlayer);

	ScriptedState twoLocal = onePlayer;
	twoLocal.name = "TwoLocalPlayers";
	twoLocal.rows.push_back(rowOf(2u, 3u, true, 37u, 0.2f, 0.45f, 0.95f));
	twoLocal.raw.camera_mode = OGB_CAMERA_SHARED;
	twoLocal.raw.flags &= ~OGB_HUD_COOP_HINT;
	twoLocal.hint.clear();
	states.push_back(twoLocal);

	ScriptedState capNotice = twoLocal;
	capNotice.name = "CapNotice";
	capNotice.rows.push_back(rowOf(3u, 12u, false, 0u, 0.3f, 0.9f, 0.3f));
	capNotice.rows.push_back(rowOf(4u, 1u, false, 0u, 0.95f, 0.85f, 0.2f));
	capNotice.raw.flags |= OGB_HUD_NOTICE;
	capNotice.notice = hudString(OGB_HUD_STRING_LOCAL_PLAYER_LIMIT);
	states.push_back(capNotice);

	ScriptedState sessionFull = twoLocal;
	sessionFull.name = "SessionFullNotice";
	sessionFull.rows.push_back(rowOf(3u, 12u, false, 0u, 0.3f, 0.9f, 0.3f));
	sessionFull.raw.flags |= OGB_HUD_NOTICE;
	sessionFull.notice = hudString(OGB_HUD_STRING_SESSION_FULL);
	states.push_back(sessionFull);

	ScriptedState legend = onePlayer;
	legend.name = "LegendOpenScaled";
	legend.raw.canvas_width = 1920.f;
	legend.raw.canvas_height = 1080.f;
	legend.raw.scoreboard_scale = 2.f;
	legend.raw.scoreboard_background_alpha = 0.5f;
	legend.raw.scheme = OGB_SCHEME_CAMERA_RELATIVE;
	legend.raw.flags = OGB_HUD_SCOREBOARD | OGB_HUD_CONTROLS | OGB_HUD_CAMERA_LOOK_ON | OGB_HUD_LEGEND_OPEN;
	legend.raw.controls_scale = 1.5f;
	legend.raw.controls_background_alpha = 0.6f;
	legend.hint.clear();
	states.push_back(legend);

	return states;
}

ogb_hud_list emptyList()
{
	ogb_hud_list list{};
	list.struct_size = sizeof(ogb_hud_list);
	list.abi_version = OGB_ABI_VERSION;
	return list;
}

struct Hud
{
	ogb_hud* hud = nullptr;
	Hud() { REQUIRE(ogb_hud_create(&hud) == OGB_OK); }
	~Hud() { ogb_hud_destroy(hud); }
	Hud(const Hud&) = delete;
	Hud& operator=(const Hud&) = delete;
};

ogb_status build(Hud& hud, const ogb_match_hud& state, FixedMeasureContext& context, ogb_hud_list& list)
{
	const ogb_text_measure measure{ &context, &fixedAdvance };
	list = emptyList();
	return ogb_hud_build(hud.hud, &state, &measure, &list);
}

bool sameBits(float left, float right)
{
	return std::bit_cast<std::uint32_t>(left) == std::bit_cast<std::uint32_t>(right);
}

bool sameColor(const ogb_hud_color& left, const hudDrawList::HudColor& right)
{
	return sameBits(left.r, right.r) && sameBits(left.g, right.g) && sameBits(left.b, right.b) && sameBits(left.a, right.a);
}

hudDrawList::MatchHud directMatchHudOf(const ScriptedState& state)
{
	hudDrawList::MatchHud hud;
	hud.canvasWidth = state.raw.canvas_width;
	hud.canvasHeight = state.raw.canvas_height;
	hudDrawList::MatchHudScoreboard board;
	for (const ogb_hud_row& raw : state.rows)
	{
		brawlerScoreboardVisualization::ScoreboardRow row;
		row.characterId = raw.sim_id;
		row.score = raw.score;
		row.isDead = raw.is_dead != 0u;
		row.ticksUntilRespawn = raw.ticks_until_respawn;
		row.swatch = brawlerScoreboardVisualization::ScoreboardInk{ raw.swatch[0], raw.swatch[1], raw.swatch[2] };
		board.rows.push_back(row);
	}
	board.scale = state.raw.scoreboard_scale;
	board.backgroundAlpha = state.raw.scoreboard_background_alpha;
	hud.scoreboard = board;
	hudDrawList::MatchHudControls controls{ &ogbHud::mappingContext() };
	controls.input.scheme = static_cast<brawlerControlsHud::MovementScheme>(state.raw.scheme - 1u);
	controls.input.view = static_cast<brawlerControlsHud::CameraView>(state.raw.camera_mode - 1u);
	controls.input.cameraLookOn = (state.raw.flags & OGB_HUD_CAMERA_LOOK_ON) != 0u;
	controls.input.legendOpen = (state.raw.flags & OGB_HUD_LEGEND_OPEN) != 0u;
	controls.scale = state.raw.controls_scale;
	controls.backgroundAlpha = state.raw.controls_background_alpha;
	hud.controls = controls;
	if ((state.raw.flags & OGB_HUD_NOTICE) != 0u)
		hud.localPlayerNotice = state.notice;
	if ((state.raw.flags & OGB_HUD_COOP_HINT) != 0u)
		hud.localCoopHint = state.hint;
	return hud;
}
} // namespace

TEST_CASE("OgbHud.TheScriptedStatesThroughTheAbiEqualOgBrawlerTestsPinnedHashes", "[ogb]")
{
	std::vector<ScriptedState> states = scriptedStates();
	REQUIRE(states.size() == std::size(kPinnedStates));
	Hud hud;
	for (std::size_t index = 0u; index < states.size(); ++index)
	{
		INFO(states[index].name);
		REQUIRE(std::string_view(states[index].name) == kPinnedStates[index].name);
		FixedMeasureContext context;
		ogb_hud_list list{};
		REQUIRE(build(hud, states[index].resolved(), context, list) == OGB_OK);
		CHECK(list.command_count == kPinnedStates[index].commands);
		CHECK(list.hash == kPinnedStates[index].listHash);
		CHECK(list.measure_calls == context.calls);

		hudDrawList::HudDrawList direct;
		hudDrawList::appendMatchHud(direct, FixedAdvanceMeasure{}, directMatchHudOf(states[index]));
		CHECK(hudDrawList::hashOf(direct) == list.hash);
	}
}

TEST_CASE("OgbHud.AHostMeasureOffByOnePixelChangesEveryPinnedHash", "[ogb]")
{
	std::vector<ScriptedState> states = scriptedStates();
	Hud hud;
	for (std::size_t index = 0u; index < states.size(); ++index)
	{
		INFO(states[index].name);
		FixedMeasureContext context;
		context.extraWidth = 1.f;
		ogb_hud_list list{};
		REQUIRE(build(hud, states[index].resolved(), context, list) == OGB_OK);
		CHECK(list.command_count == kPinnedStates[index].commands);
		CHECK(list.hash != kPinnedStates[index].listHash);
	}
}

TEST_CASE("OgbHud.TheListViewIsOgBrawlersListFieldForFieldWithZeroedPadding", "[ogb]")
{
	std::vector<ScriptedState> states = scriptedStates();
	Hud hud;
	for (ScriptedState& state : states)
	{
		INFO(state.name);
		FixedMeasureContext context;
		ogb_hud_list list{};
		REQUIRE(build(hud, state.resolved(), context, list) == OGB_OK);
		hudDrawList::HudDrawList direct;
		hudDrawList::appendMatchHud(direct, FixedAdvanceMeasure{}, directMatchHudOf(state));
		REQUIRE(list.command_count == direct.commands().size());
		REQUIRE(list.rect_count == direct.rects().size());
		REQUIRE(list.line_count == direct.lines().size());
		REQUIRE(list.text_count == direct.texts().size());
		REQUIRE(list.text_byte_count == direct.textBytes().size());
		CHECK(std::string_view(list.text_bytes, list.text_byte_count) == direct.textBytes());
		for (std::uint32_t index = 0u; index < list.command_count; ++index)
		{
			CHECK(list.commands[index].kind == static_cast<std::uint8_t>(direct.commands()[index].kind));
			CHECK(list.commands[index].index == direct.commands()[index].index);
			CHECK((list.commands[index].reserved0[0] | list.commands[index].reserved0[1] | list.commands[index].reserved0[2]) == 0u);
		}
		for (std::uint32_t index = 0u; index < list.rect_count; ++index)
		{
			const hudDrawList::HudRect& rect = direct.rects()[index];
			CHECK((sameBits(list.rects[index].x, rect.x) && sameBits(list.rects[index].y, rect.y)
				&& sameBits(list.rects[index].width, rect.width) && sameBits(list.rects[index].height, rect.height)
				&& sameColor(list.rects[index].color, rect.color)));
		}
		for (std::uint32_t index = 0u; index < list.text_count; ++index)
		{
			const hudDrawList::HudText& text = direct.texts()[index];
			CHECK((sameBits(list.texts[index].x, text.x) && sameBits(list.texts[index].y, text.y)
				&& sameBits(list.texts[index].scale, text.scale) && sameColor(list.texts[index].color, text.color)
				&& list.texts[index].font == text.font && list.texts[index].text_offset == text.textOffset
				&& list.texts[index].text_length == text.textLength));
		}
	}
}

TEST_CASE("OgbHud.TheStringsAreOgBrawlersNoticeAndHintTexts", "[ogb]")
{
	CHECK(hudString(OGB_HUD_STRING_LOCAL_PLAYER_LIMIT)
		== brawlerJoinScreen::localPlayerLimitNoticeText(og::brawler::session::maxLocalPlayersPerClient));
	CHECK(hudString(OGB_HUD_STRING_SESSION_FULL)
		== brawlerJoinScreen::localPlayerSessionFullNoticeText(og::brawler::session::maxPlayersPerServer));
	CHECK(hudString(OGB_HUD_STRING_LOCAL_COOP_HINT) == brawlerJoinScreen::localCoopHintText());
	const char* text = nullptr;
	std::uint32_t length = 0u;
	CHECK(ogb_hud_string(0u, &text, &length) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_hud_string(4u, &text, &length) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_hud_string(OGB_HUD_STRING_LOCAL_COOP_HINT, nullptr, &length) == OGB_INVALID_ARGUMENT);
}

TEST_CASE("OgbHud.ARefusedStateOrMeasureLeavesAnEmptyList", "[ogb]")
{
	std::vector<ScriptedState> states = scriptedStates();
	ScriptedState& cap = states[2];
	Hud hud;
	FixedMeasureContext context;
	ogb_hud_list list{};
	REQUIRE(build(hud, cap.resolved(), context, list) == OGB_OK);
	REQUIRE(list.command_count > 0u);

	const auto refused = [&](const ogb_match_hud& state, ogb_status expected)
	{
		FixedMeasureContext fresh;
		ogb_hud_list out{};
		CHECK(build(hud, state, fresh, out) == expected);
		CHECK(out.command_count == 0u);
		CHECK(out.commands == nullptr);
		CHECK(out.text_byte_count == 0u);
	};

	ogb_match_hud state = cap.resolved();
	state.flags |= 128u;
	refused(state, OGB_INVALID_ARGUMENT);
	state = cap.resolved();
	state.scheme = OGB_SCHEME_KEEP;
	refused(state, OGB_INVALID_ARGUMENT);
	state = cap.resolved();
	state.camera_mode = OGB_CAMERA_NONE;
	refused(state, OGB_INVALID_ARGUMENT);
	state = cap.resolved();
	state.canvas_width = std::numeric_limits<float>::quiet_NaN();
	refused(state, OGB_INVALID_ARGUMENT);
	state = cap.resolved();
	state.row_element_size = sizeof(ogb_hud_row) + 4u;
	refused(state, OGB_INVALID_ARGUMENT);
	state = cap.resolved();
	state.rows = nullptr;
	refused(state, OGB_INVALID_ARGUMENT);
	state = cap.resolved();
	state.notice = nullptr;
	refused(state, OGB_INVALID_ARGUMENT);
	state = cap.resolved();
	state.flags &= ~OGB_HUD_NOTICE;
	refused(state, OGB_INVALID_ARGUMENT);
	std::vector<ogb_hud_row> badRows = cap.rows;
	badRows[1].is_dead = 2u;
	state = cap.resolved();
	state.rows = badRows.data();
	refused(state, OGB_INVALID_ARGUMENT);
	badRows = cap.rows;
	badRows[0].swatch[1] = std::numeric_limits<float>::infinity();
	state.rows = badRows.data();
	refused(state, OGB_INVALID_ARGUMENT);
	state = cap.resolved();
	state.struct_size -= 8u;
	{
		FixedMeasureContext fresh;
		ogb_hud_list out{};
		CHECK(build(hud, state, fresh, out) == OGB_BAD_SIZE);
	}

	FixedMeasureContext nan;
	nan.override = true;
	nan.overrideWidth = std::numeric_limits<float>::quiet_NaN();
	ogb_hud_list out{};
	CHECK(build(hud, cap.resolved(), nan, out) == OGB_INVALID_ARGUMENT);
	CHECK(out.command_count == 0u);
	CHECK(nan.calls > 0u);
	FixedMeasureContext negative;
	negative.override = true;
	negative.overrideWidth = -1.f;
	CHECK(build(hud, cap.resolved(), negative, out) == OGB_INVALID_ARGUMENT);
	CHECK(out.command_count == 0u);

	const ogb_text_measure noFunction{ &context, nullptr };
	out = emptyList();
	CHECK(ogb_hud_build(hud.hud, &cap.resolved(), &noFunction, &out) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_hud_build(hud.hud, &cap.resolved(), nullptr, &out) == OGB_INVALID_ARGUMENT);
	const ogb_text_measure measure{ &context, &fixedAdvance };
	CHECK(ogb_hud_build(nullptr, &cap.resolved(), &measure, &out) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_hud_build(hud.hud, &cap.resolved(), &measure, nullptr) == OGB_INVALID_ARGUMENT);
	out.abi_version = OGB_ABI_VERSION + 1u;
	CHECK(ogb_hud_build(hud.hud, &cap.resolved(), &measure, &out) == OGB_BAD_VERSION);
	CHECK(ogb_hud_create(nullptr) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_hud_destroy(nullptr) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_match_hud_init(nullptr) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_hud_settings_init(nullptr) == OGB_INVALID_ARGUMENT);
}

TEST_CASE("OgbHud.TheDefaultsAreOgBrawlersAndAnOutOfRangeScaleIsClampedAsUnrealReadsIt", "[ogb]")
{
	ogb_match_hud state{};
	REQUIRE(ogb_match_hud_init(&state) == OGB_OK);
	CHECK(state.struct_size == sizeof(ogb_match_hud));
	CHECK(state.scheme == static_cast<std::uint32_t>(brawlerControlsHud::MovementScheme::AimRelative) + 1u);
	CHECK(state.camera_mode == OGB_CAMERA_SOLO);
	CHECK(state.scoreboard_scale == brawlerScoreboardVisualization::kScoreboardDefaultScale);
	CHECK(state.scoreboard_background_alpha == brawlerScoreboardVisualization::kScoreboardDefaultBackgroundAlpha);
	CHECK(state.controls_scale == brawlerControlsHud::kControlsHudDefaultScale);
	CHECK(state.controls_background_alpha == brawlerControlsHud::kControlsHudDefaultBackgroundAlpha);
	CHECK(state.join_screen_scale == brawlerJoinScreen::kJoinScreenDefaultScale);
	ogb_hud_settings settings{};
	REQUIRE(ogb_hud_settings_init(&settings) == OGB_OK);
	CHECK(settings.flags == (OGB_HUD_SCOREBOARD | OGB_HUD_CONTROLS | OGB_HUD_NOTICE | OGB_HUD_COOP_HINT));

	std::vector<ScriptedState> states = scriptedStates();
	ScriptedState wide = states[0];
	wide.raw.scoreboard_scale = 40.f;
	ScriptedState clamped = states[0];
	clamped.raw.scoreboard_scale = brawlerScoreboardVisualization::kScoreboardMaxScale;
	Hud hud;
	FixedMeasureContext context;
	ogb_hud_list wideList{};
	ogb_hud_list clampedList{};
	REQUIRE(build(hud, wide.resolved(), context, wideList) == OGB_OK);
	const std::uint64_t wideHash = wideList.hash;
	REQUIRE(build(hud, clamped.resolved(), context, clampedList) == OGB_OK);
	CHECK(wideHash == clampedList.hash);
}

namespace
{
struct PeerHudRun
{
	std::mutex mutex;
	std::uint64_t stage = 0u;
	std::uint64_t waited = 0u;
	std::optional<std::string> soloText;
	std::uint32_t soloRows = 0u;
	std::uint32_t soloCommands = 0u;
	ogb_status nanStatus = OGB_OK;
	std::uint32_t nanCommands = 0u;
	std::uint32_t nanCalls = 0u;
	std::uint32_t afterNanCommands = 0u;
	std::optional<std::string> duoText;
	std::uint32_t duoRows = 0u;
	std::optional<std::string> capText;
	std::uint32_t capRefusal = OGB_OK;
	std::atomic<bool> done{ false };
};

std::vector<ogb_local_player> playersOf(ogb_peer* peer)
{
	std::vector<ogb_local_player> players(8u);
	std::uint32_t count = 0u;
	ogb_peer_local_players(peer, players.data(), sizeof(ogb_local_player), &count);
	players.resize(std::min<std::size_t>(count, players.size()));
	return players;
}

struct PeerHudSnapshot
{
	ogb_status status = OGB_OK;
	std::string text;
	std::uint32_t swatches = 0u;
	std::uint32_t commands = 0u;
	std::uint32_t calls = 0u;
};

PeerHudSnapshot peerHudOf(ogb_peer* peer, FixedMeasureContext context = {})
{
	ogb_camera_view view{};
	view.struct_size = sizeof(ogb_camera_view);
	view.abi_version = OGB_ABI_VERSION;
	ogb_peer_camera(peer, 0u, 16.f / 9.f, &view);
	ogb_hud_settings settings{};
	ogb_hud_settings_init(&settings);
	settings.canvas_width = 1280.f;
	settings.canvas_height = 720.f;
	const ogb_text_measure measure{ &context, &fixedAdvance };
	ogb_hud_list list = emptyList();
	PeerHudSnapshot snapshot;
	snapshot.status = ogb_peer_hud(peer, &settings, &measure, &list);
	snapshot.text = std::string(list.text_bytes == nullptr ? "" : list.text_bytes, list.text_byte_count);
	snapshot.commands = list.command_count;
	snapshot.calls = context.calls;
	for (std::uint32_t index = 0u; index < list.rect_count; ++index)
	{
		const ogb_hud_rect& rect = list.rects[index];
		snapshot.swatches += rect.color.a == 1.f ? 1u : 0u;
	}
	return snapshot;
}

void peerHudFrame(PeerHudRun& run, ogb_peer* peer)
{
	if (run.done.load())
		return;
	const std::vector<ogb_local_player> players = playersOf(peer);
	if (players.size() < 2u)
		return;
	const ogb_peer_info info = infoOf(peer);
	const PeerHudSnapshot hud = peerHudOf(peer);
	const std::lock_guard<std::mutex> lock(run.mutex);
	switch (run.stage)
	{
	case 0u:
		if (info.own_sim_id != 0u && hud.commands > 0u && ++run.waited >= 60u)
		{
			run.soloText = hud.text;
			run.soloRows = hud.swatches;
			run.soloCommands = hud.commands;
			FixedMeasureContext nan;
			nan.override = true;
			nan.overrideWidth = std::numeric_limits<float>::quiet_NaN();
			const PeerHudSnapshot refused = peerHudOf(peer, nan);
			run.nanStatus = refused.status;
			run.nanCommands = refused.commands;
			run.nanCalls = refused.calls;
			run.afterNanCommands = peerHudOf(peer).commands;
			std::uint8_t index = 0u;
			ogb_peer_local_player_join(peer, &index);
			run.stage = 1u;
			run.waited = 0u;
		}
		break;
	case 1u:
		if (players[1].state == OGB_LOCAL_PLAYER_LIVE && hud.swatches >= 2u && ++run.waited >= 30u)
		{
			run.duoText = hud.text;
			run.duoRows = hud.swatches;
			std::uint8_t index = 0u;
			ogb_peer_local_player_join(peer, &index);
			ogb_peer_local_player_join(peer, &index);
			run.capRefusal = static_cast<std::uint32_t>(ogb_peer_local_player_join(peer, &index));
			run.stage = 2u;
			run.waited = 0u;
		}
		else if (++run.waited >= 600u)
		{
			run.stage = 3u;
		}
		break;
	case 2u:
		run.capText = hud.text;
		run.stage = 3u;
		break;
	default:
		run.done.store(true);
		break;
	}
}
} // namespace

TEST_CASE("OgbHud.APeersHudListsItsBrawlersTheControlsTheHintAndTheCapNotice", "[ogb]")
{
	PeerHudRun run;
	ogb_peer_config authority = authorityConfig();
	PeerThread server(authority);
	REQUIRE(server.waitOpened(20.0));
	ogb_peer_config client = clientConfig(server.boundPort());
	PeerThread joiner(client, [&run](ogb_peer* peer) { peerHudFrame(run, peer); });
	waitUntil([&run] { return run.done.load(); }, 60.0);
	joiner.join();
	server.join();

	const std::lock_guard<std::mutex> lock(run.mutex);
	const std::string hint = brawlerJoinScreen::localCoopHintText();
	const std::string cap = brawlerJoinScreen::localPlayerLimitNoticeText(og::brawler::session::maxLocalPlayersPerClient);
	REQUIRE(run.soloText.has_value());
	CHECK(run.soloRows == 1u);
	CHECK(run.soloText->find(hint) != std::string::npos);
	CHECK(run.soloText->find(cap) == std::string::npos);
	CHECK(run.nanStatus == OGB_INVALID_ARGUMENT);
	CHECK(run.nanCommands == 0u);
	CHECK(run.nanCalls > 0u);
	CHECK(run.afterNanCommands == run.soloCommands);
	const std::vector<brawlerControlsHud::IndicatorRow> soloRows =
		brawlerControlsHud::indicatorRows(ogbHud::mappingContext(), brawlerControlsHud::ControlsHudInput{});
	REQUIRE_FALSE(soloRows.empty());
	for (const brawlerControlsHud::IndicatorRow& row : soloRows)
		CHECK(run.soloText->find(row.keys) != std::string::npos);
	REQUIRE(run.duoText.has_value());
	CHECK(run.duoRows == 2u);
	CHECK(run.duoText->find(hint) == std::string::npos);
	CHECK(run.capRefusal == static_cast<std::uint32_t>(OGB_LOCAL_PLAYER_LIMIT));
	REQUIRE(run.capText.has_value());
	CHECK(run.capText->find(cap) != std::string::npos);
	CHECK(run.capText->find(hint) == std::string::npos);
}

TEST_CASE("OgbHud.APeerHudRefusesABadSettingOrMeasureAndAnotherThread", "[ogb]")
{
	ogb_peer_config config = authorityConfig();
	ogb_peer* peer = nullptr;
	REQUIRE(ogb_peer_create(&config, &peer) == OGB_OK);
	ogb_hud_settings settings{};
	REQUIRE(ogb_hud_settings_init(&settings) == OGB_OK);
	FixedMeasureContext context;
	const ogb_text_measure measure{ &context, &fixedAdvance };
	ogb_hud_list list = emptyList();
	CHECK(ogb_peer_hud(peer, &settings, &measure, &list) == OGB_OK);
	CHECK(list.command_count == 0u);
	CHECK(list.hash == hudDrawList::hashOf(hudDrawList::HudDrawList{}));
	settings.flags |= OGB_HUD_CAMERA_LOOK_ON;
	CHECK(ogb_peer_hud(peer, &settings, &measure, &list) == OGB_INVALID_ARGUMENT);
	REQUIRE(ogb_hud_settings_init(&settings) == OGB_OK);
	settings.canvas_height = -1.f;
	CHECK(ogb_peer_hud(peer, &settings, &measure, &list) == OGB_INVALID_ARGUMENT);
	REQUIRE(ogb_hud_settings_init(&settings) == OGB_OK);
	settings.struct_size = 4u;
	CHECK(ogb_peer_hud(peer, &settings, &measure, &list) == OGB_BAD_SIZE);
	REQUIRE(ogb_hud_settings_init(&settings) == OGB_OK);
	CHECK(ogb_peer_hud(peer, &settings, nullptr, &list) == OGB_INVALID_ARGUMENT);
	ogb_status other = OGB_OK;
	std::thread([&] { other = ogb_peer_hud(peer, &settings, &measure, &list); }).join();
	CHECK(other == OGB_WRONG_THREAD);
	CHECK(ogb_peer_destroy(peer) == OGB_OK);
}
