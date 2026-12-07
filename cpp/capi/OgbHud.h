#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbHud-rationale.md · docs/OgbHud-guards.md

#include "og_brawler.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "glm/vec2.hpp"
#include "OGBrawler/BrawlerControlsHud.h"
#include "OGBrawler/BrawlerJoinScreen.h"
#include "OGBrawler/BrawlerScoreboardVisualization.h"
#include "OGBrawler/InputMapping/GameInputMapping.h"
#include "OGBrawler/Presentation/HudDrawList.h"
#include "OGBrawler/SessionConstants.h"

namespace ogbHud
{
static_assert(OGB_HUD_COMMAND_RECT == static_cast<uint32_t>(hudDrawList::HudCommandKind::Rect)
		&& OGB_HUD_COMMAND_LINE == static_cast<uint32_t>(hudDrawList::HudCommandKind::Line)
		&& OGB_HUD_COMMAND_TEXT == static_cast<uint32_t>(hudDrawList::HudCommandKind::Text),
	"OGB_HUD_COMMAND_* are og-brawler's hudDrawList::HudCommandKind values, value for value");
static_assert(sizeof(hudDrawList::HudCommandKind) == sizeof(ogb_hud_command::kind),
	"ogb_hud_command::kind holds og-brawler's HudCommandKind, a uint8_t");
static_assert(OGB_HUD_SMALL_FONT == hudDrawList::kHudSmallFont, "OGB_HUD_SMALL_FONT is og-brawler's kHudSmallFont");
static_assert(sizeof(ogb_hud_color) == sizeof(hudDrawList::HudColor) && sizeof(ogb_hud_command) == sizeof(hudDrawList::HudCommand)
		&& sizeof(ogb_hud_rect) == sizeof(hudDrawList::HudRect) && sizeof(ogb_hud_line) == sizeof(hudDrawList::HudLine)
		&& sizeof(ogb_hud_text) == sizeof(hudDrawList::HudText),
	"the ogb_hud_* elements are og-brawler's hudDrawList elements field for field (HudCommand 8, HudRect 32, HudLine 36, "
	"HudText 40 bytes)");
static_assert(offsetof(ogb_hud_rect, color) == offsetof(hudDrawList::HudRect, color)
		&& offsetof(ogb_hud_line, color) == offsetof(hudDrawList::HudLine, color)
		&& offsetof(ogb_hud_text, color) == offsetof(hudDrawList::HudText, color)
		&& offsetof(ogb_hud_text, font) == offsetof(hudDrawList::HudText, font)
		&& offsetof(ogb_hud_text, text_offset) == offsetof(hudDrawList::HudText, textOffset)
		&& offsetof(ogb_hud_text, text_length) == offsetof(hudDrawList::HudText, textLength)
		&& offsetof(ogb_hud_command, index) == offsetof(hudDrawList::HudCommand, index),
	"the ogb_hud_* elements keep og-brawler's field order");
static_assert(sizeof(ogb_hud_row::swatch) == sizeof(brawlerScoreboardVisualization::ScoreboardInk),
	"ogb_hud_row::swatch holds og-brawler's ScoreboardInk, three linear floats");

inline constexpr uint32_t kMatchFlags = OGB_HUD_SCOREBOARD | OGB_HUD_CONTROLS | OGB_HUD_NOTICE | OGB_HUD_COOP_HINT
	| OGB_HUD_LEGEND_OPEN | OGB_HUD_CAMERA_LOOK_ON | OGB_HUD_LEGACY_STICK_SWAP;
inline constexpr uint32_t kSettingsFlags = OGB_HUD_SCOREBOARD | OGB_HUD_CONTROLS | OGB_HUD_NOTICE | OGB_HUD_COOP_HINT
	| OGB_HUD_LEGEND_OPEN;
inline constexpr uint32_t kDefaultSettingsFlags = OGB_HUD_SCOREBOARD | OGB_HUD_CONTROLS | OGB_HUD_NOTICE | OGB_HUD_COOP_HINT;

inline const dInput::MappingContext& mappingContext()
{
	static const dInput::MappingContext context = dInput::gameMapping::buildDefaultContext();
	return context;
}

inline const std::string& hudString(uint32_t which)
{
	static const std::string limit =
		brawlerJoinScreen::localPlayerLimitNoticeText(og::brawler::session::maxLocalPlayersPerClient);
	static const std::string full = brawlerJoinScreen::localPlayerSessionFullNoticeText(og::brawler::session::maxPlayersPerServer);
	static const std::string hint = brawlerJoinScreen::localCoopHintText();
	static const std::string none;
	switch (which)
	{
	case OGB_HUD_STRING_LOCAL_PLAYER_LIMIT:
		return limit;
	case OGB_HUD_STRING_SESSION_FULL:
		return full;
	case OGB_HUD_STRING_LOCAL_COOP_HINT:
		return hint;
	default:
		return none;
	}
}

class HostMeasure
{
public:
	explicit HostMeasure(const ogb_text_measure& host)
		: m_host(host)
	{
	}

	// ⛔G-01  docs/OgbHud-guards.md
	glm::vec2 size(std::string_view text, std::uint32_t font, float scale) const
	{
		float out[2] = { 0.f, 0.f };
		m_host.measure(m_host.ctx, text.empty() ? "" : text.data(), static_cast<uint32_t>(text.size()), font, scale, out);
		++m_calls;
		if (!std::isfinite(out[0]) || !std::isfinite(out[1]) || out[0] < 0.f || out[1] < 0.f)
		{
			m_refused = true;
			return glm::vec2(0.f, 0.f);
		}
		return glm::vec2(out[0], out[1]);
	}

	uint32_t calls() const { return m_calls; }
	bool refused() const { return m_refused; }

private:
	const ogb_text_measure& m_host;
	mutable uint32_t m_calls = 0u;
	mutable bool m_refused = false;
};
static_assert(hudDrawList::TextMeasure<HostMeasure>);

inline bool validMeasure(const ogb_text_measure* measure)
{
	return measure != nullptr && measure->measure != nullptr;
}

inline ogb_hud_color colorOf(const hudDrawList::HudColor& color)
{
	return ogb_hud_color{ color.r, color.g, color.b, color.a };
}

class PublishedHud
{
public:
	ogb_status build(const hudDrawList::MatchHud& hud, const ogb_text_measure& host)
	{
		m_list.clear();
		const HostMeasure measure(host);
		hudDrawList::appendMatchHud(m_list, measure, hud);
		m_measureCalls = measure.calls();
		// ⛔G-02  docs/OgbHud-guards.md
		if (measure.refused())
		{
			clear();
			return OGB_INVALID_ARGUMENT;
		}
		publish();
		return OGB_OK;
	}

	void clear()
	{
		m_list.clear();
		m_commands.clear();
		m_rects.clear();
		m_lines.clear();
		m_texts.clear();
		m_hash = hudDrawList::hashOf(m_list);
	}

	void writeView(ogb_hud_list& out) const
	{
		out.commands = m_commands.empty() ? nullptr : m_commands.data();
		out.rects = m_rects.empty() ? nullptr : m_rects.data();
		out.lines = m_lines.empty() ? nullptr : m_lines.data();
		out.texts = m_texts.empty() ? nullptr : m_texts.data();
		out.text_bytes = m_list.textBytes().empty() ? nullptr : m_list.textBytes().data();
		out.command_count = static_cast<uint32_t>(m_commands.size());
		out.rect_count = static_cast<uint32_t>(m_rects.size());
		out.line_count = static_cast<uint32_t>(m_lines.size());
		out.text_count = static_cast<uint32_t>(m_texts.size());
		out.text_byte_count = static_cast<uint32_t>(m_list.textBytes().size());
		out.measure_calls = m_measureCalls;
		out.hash = m_hash;
	}

	const hudDrawList::HudDrawList& list() const { return m_list; }

private:
	void publish()
	{
		m_commands.clear();
		m_rects.clear();
		m_lines.clear();
		m_texts.clear();
		for (const hudDrawList::HudCommand& command : m_list.commands())
		{
			ogb_hud_command record{};
			record.kind = static_cast<uint8_t>(command.kind);
			record.index = command.index;
			m_commands.push_back(record);
		}
		for (const hudDrawList::HudRect& rect : m_list.rects())
			m_rects.push_back(ogb_hud_rect{ rect.x, rect.y, rect.width, rect.height, colorOf(rect.color) });
		for (const hudDrawList::HudLine& line : m_list.lines())
			m_lines.push_back(ogb_hud_line{ line.startX, line.startY, line.endX, line.endY, line.thickness, colorOf(line.color) });
		for (const hudDrawList::HudText& text : m_list.texts())
			m_texts.push_back(ogb_hud_text{ text.x, text.y, text.scale, colorOf(text.color), text.font, text.textOffset, text.textLength });
		m_hash = hudDrawList::hashOf(m_list);
	}

	hudDrawList::HudDrawList m_list;
	std::vector<ogb_hud_command> m_commands;
	std::vector<ogb_hud_rect> m_rects;
	std::vector<ogb_hud_line> m_lines;
	std::vector<ogb_hud_text> m_texts;
	uint32_t m_measureCalls = 0u;
	uint64_t m_hash = hudDrawList::hashOf(hudDrawList::HudDrawList{});
};

inline bool finiteCanvas(float width, float height)
{
	return std::isfinite(width) && std::isfinite(height) && width >= 0.f && height >= 0.f;
}

inline void applyScales(hudDrawList::MatchHud& hud, float joinScreenScale, float scoreboardScale, float scoreboardAlpha,
	float controlsScale, float controlsAlpha)
{
	hud.joinScreenScale = brawlerJoinScreen::clampJoinScreenScale(joinScreenScale);
	if (hud.scoreboard.has_value())
	{
		hud.scoreboard->scale = brawlerScoreboardVisualization::clampScoreboardScale(scoreboardScale);
		hud.scoreboard->backgroundAlpha = brawlerScoreboardVisualization::clampScoreboardBackgroundAlpha(scoreboardAlpha);
	}
	if (hud.controls.has_value())
	{
		hud.controls->scale = brawlerControlsHud::clampControlsHudScale(controlsScale);
		hud.controls->backgroundAlpha = brawlerControlsHud::clampControlsHudBackgroundAlpha(controlsAlpha);
	}
}

inline std::optional<brawlerScoreboardVisualization::ScoreboardRow> rowOf(const ogb_hud_row& raw)
{
	if (raw.is_dead > 1u || raw.reserved0[0] != 0u || raw.reserved0[1] != 0u || raw.reserved0[2] != 0u
		|| !std::isfinite(raw.swatch[0]) || !std::isfinite(raw.swatch[1]) || !std::isfinite(raw.swatch[2]))
		return std::nullopt;
	brawlerScoreboardVisualization::ScoreboardRow row;
	row.characterId = raw.sim_id;
	row.score = raw.score;
	row.isDead = raw.is_dead != 0u;
	row.ticksUntilRespawn = raw.ticks_until_respawn;
	row.swatch = brawlerScoreboardVisualization::ScoreboardInk{ raw.swatch[0], raw.swatch[1], raw.swatch[2] };
	return row;
}

inline std::optional<std::string> textOf(bool wanted, const char* text, uint32_t length, bool& valid)
{
	if (!wanted)
	{
		valid = valid && text == nullptr && length == 0u;
		return std::nullopt;
	}
	if (text == nullptr && length > 0u)
	{
		valid = false;
		return std::nullopt;
	}
	return std::string(text == nullptr ? "" : text, length);
}

inline std::optional<hudDrawList::MatchHud> matchHudOf(const ogb_match_hud& raw)
{
	using brawlerControlsHud::CameraView;
	using brawlerControlsHud::MovementScheme;

	if ((raw.flags & ~kMatchFlags) != 0u || !finiteCanvas(raw.canvas_width, raw.canvas_height))
		return std::nullopt;
	hudDrawList::MatchHud hud;
	hud.canvasWidth = raw.canvas_width;
	hud.canvasHeight = raw.canvas_height;
	const bool scoreboard = (raw.flags & OGB_HUD_SCOREBOARD) != 0u;
	if (!scoreboard && (raw.rows != nullptr || raw.row_count != 0u))
		return std::nullopt;
	if (scoreboard)
	{
		if (raw.row_count > 0u && (raw.rows == nullptr || raw.row_element_size != sizeof(ogb_hud_row)))
			return std::nullopt;
		hudDrawList::MatchHudScoreboard board;
		for (uint32_t index = 0u; index < raw.row_count; ++index)
		{
			const std::optional<brawlerScoreboardVisualization::ScoreboardRow> row = rowOf(raw.rows[index]);
			if (!row.has_value())
				return std::nullopt;
			board.rows.push_back(*row);
		}
		hud.scoreboard = std::move(board);
	}
	if ((raw.flags & OGB_HUD_CONTROLS) != 0u)
	{
		if (raw.scheme < OGB_SCHEME_CAMERA_RELATIVE || raw.scheme > OGB_SCHEME_AIM_RELATIVE_SWAPPED
			|| (raw.camera_mode != OGB_CAMERA_SOLO && raw.camera_mode != OGB_CAMERA_SHARED))
			return std::nullopt;
		hudDrawList::MatchHudControls controls;
		controls.context = &mappingContext();
		controls.input.scheme = static_cast<MovementScheme>(raw.scheme - 1u);
		controls.input.view = static_cast<CameraView>(raw.camera_mode - 1u);
		controls.input.cameraLookOn = (raw.flags & OGB_HUD_CAMERA_LOOK_ON) != 0u;
		controls.input.legendOpen = (raw.flags & OGB_HUD_LEGEND_OPEN) != 0u;
		controls.input.legacyStickSwap = (raw.flags & OGB_HUD_LEGACY_STICK_SWAP) != 0u;
		hud.controls = controls;
	}
	bool valid = true;
	hud.localPlayerNotice = textOf((raw.flags & OGB_HUD_NOTICE) != 0u, raw.notice, raw.notice_length, valid);
	hud.localCoopHint = textOf((raw.flags & OGB_HUD_COOP_HINT) != 0u, raw.hint, raw.hint_length, valid);
	if (!valid)
		return std::nullopt;
	applyScales(hud, raw.join_screen_scale, raw.scoreboard_scale, raw.scoreboard_background_alpha, raw.controls_scale,
		raw.controls_background_alpha);
	return hud;
}

inline void initMatchHud(ogb_match_hud& state)
{
	state = ogb_match_hud{};
	state.struct_size = sizeof(ogb_match_hud);
	state.abi_version = OGB_ABI_VERSION;
	state.scheme = static_cast<uint32_t>(brawlerControlsHud::ControlsHudInput{}.scheme) + 1u;
	state.camera_mode = static_cast<uint32_t>(brawlerControlsHud::ControlsHudInput{}.view) + 1u;
	state.join_screen_scale = brawlerJoinScreen::kJoinScreenDefaultScale;
	state.scoreboard_scale = brawlerScoreboardVisualization::kScoreboardDefaultScale;
	state.scoreboard_background_alpha = brawlerScoreboardVisualization::kScoreboardDefaultBackgroundAlpha;
	state.controls_scale = brawlerControlsHud::kControlsHudDefaultScale;
	state.controls_background_alpha = brawlerControlsHud::kControlsHudDefaultBackgroundAlpha;
	state.row_element_size = sizeof(ogb_hud_row);
}

inline void initSettings(ogb_hud_settings& settings)
{
	settings = ogb_hud_settings{};
	settings.struct_size = sizeof(ogb_hud_settings);
	settings.abi_version = OGB_ABI_VERSION;
	settings.flags = kDefaultSettingsFlags;
	settings.join_screen_scale = brawlerJoinScreen::kJoinScreenDefaultScale;
	settings.scoreboard_scale = brawlerScoreboardVisualization::kScoreboardDefaultScale;
	settings.scoreboard_background_alpha = brawlerScoreboardVisualization::kScoreboardDefaultBackgroundAlpha;
	settings.controls_scale = brawlerControlsHud::kControlsHudDefaultScale;
	settings.controls_background_alpha = brawlerControlsHud::kControlsHudDefaultBackgroundAlpha;
}
} // namespace ogbHud
