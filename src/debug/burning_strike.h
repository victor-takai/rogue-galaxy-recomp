#pragma once

#include "ps2_runtime.h"

namespace rg::debug
{

// RG_FORCE_BURNING_STRIKE=LEVEL: the Burning Strike gauges of the members
// fighting filled to that level, 1 to 3, to test the strike without filling a gauge
// by play. The level is the number of button presses the strike asks for:
// 5, 7 or 9.
//
// Each character holds its gauge's points at +0x4BD, its level at +0x4BE,
// and at +0x4BF a byte a rise of the level sets (2 for the leader, 3 for
// another; the allies' AI rolls against it, AiCmdCharaGaugeLevelRollMaybe,
// 0x2C2FF0). In play the points come from the battle's events
// (CharaGaugeAddFromStatusMaybe, 0x3AAC10, only for a character who has
// learned ability 0x86, which gives the highest level), and the level is
// the highest whose threshold they reach (BtlElemParamGetGaugeThreshold,
// 0x3F9480: signed bytes at +0xCA to +0xCC of the battle's parameters).
// The leader starts the strike with R1 held and Square pressed, facing a
// nearby enemy about level with it (from half a unit below it to one
// above), when the level is above 0 and the battle allows it
// (PlayerControlUpdateMaybe, 0x1FC4A0; the enemy comes from
// ActionMgrFindLiftableInFrontMaybe, 0x232DE0, its call returning to
// 0x1FC7A0); BattleModeUpdate (0x280220) then reads the level for the
// number of presses, and once the strike is over GameDataAttackChainEnd
// (0x3E65B0) empties the gauge through CharaGaugeReset (0x3AA180).
//
// Two hooks write the level, the points that level takes and, when the
// level rises, +0x4BF into each member fighting (the party's +0x18C count
// and +0x190 ids; those who have not joined, or wait in reserve, are left
// as they are): one on CharaResetBattleVars (0x3AA9F0), before it runs, at
// each battle's start, and one on CharaGaugeReset, in its place, so the
// gauge is full again as soon as a strike ends (the gauge's emptying, its
// sound and its flash, are not seen). Nothing is written when the battle's
// parameters are not there to read: the game's own runs. GameDataBattleBegin
// (0x3E6930) skips CharaResetBattleVars, and so the first hook, when bit 0
// of +0x24C of the character system (what +0x20 of GameData, 0x4B8B30,
// points to) is set: those battles start with the gauges as the one before
// left them. Forcing the answers of
// CharaGaugeAddFromStatusMaybe or of the thresholds (RG_FORCE_RETURN) writes
// nothing: they are asked only while points are added, which a character
// without the ability never gets.
//
// What stays the game's:
// - The battles that do not allow the strike (a flag of the battle, +0x7E
//   bit 3 of what +0x18 of its state points to) still do not.
// - A member knocked out has the gauge emptied (CharaOnDeath, 0x3AA600,
//   empties it directly) until the next battle; but one knocked out during
//   their own strike has it filled again at the strike's end, which play
//   would have emptied.
// - The gauges stay as written: the game keeps them from one battle to the
//   next, and a save holds them (a character is saved from +4 to +0x4C0),
//   so a save made with this on keeps the forced level, in place of one
//   earned by play.
// - The leader's gauge on screen (normal overlay, LeaderHudGaugeLevelRefresh
//   0x507FF0) shows only once story flag 0x3ED is set and a party member has
//   learned ability 0x86; the strike needs neither. A level above the one
//   the character's ability allows is a state play never reaches; how the
//   gauge on screen draws it was not seen.
//
// Each gauge written is logged as a [burning] line.
void installForcedBurningStrike(PS2Runtime &runtime);

} // namespace rg::debug
