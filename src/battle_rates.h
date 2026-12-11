#pragma once

class PS2Runtime;

// How often random battles come, with a Challenge or not, what they pay, and
// whether insects get away from traps.
//
// Encounters come by distance: each frame TaskAddEncountDist (0x1F6D90)
// hands the distance the party leader walked to CharaSysEncounterDistTick
// (0x3A5890, f12), which takes it off a countdown (a double at +0x20 of the
// party's system) and queues a battle at 0; the next countdown is drawn from
// the area's encounter record. The menu's game number `encounter_rate`, a
// percentage, scales that distance: 0 for no random battles, 200 for twice
// as many.
//
// BattleCalcResults (0x3A2100) totals the defeated enemies' experience into
// its results block (+0x248 of its argument, +0x0), capped at 9999 (0x465C90),
// then adds each enemy's money, drawn between its minimum and maximum, with
// PartyAddMoney (0x3C8E90, the call returning to 0x3A2944), and last gives
// every member the total (CharaAddExp, from 0x3A2D38), halved in reserve, the
// cap applied again. `battle_experience` scales the total at the first of
// those money calls, before anyone gets it, so the results screen shows what
// was given, and `battle_money` each enemy's money. Shops, chests and the
// story's rewards stay as they are.
//
// Each enemy then drops each of the items its data lists when 100 times a
// RandFloat (0x13C010, the call returning to 0x3A2990) is under the item's
// chance in percent (2 to 10 for the enemies of Salgin's battle bench).
// `item_drops` divides that draw, multiplying every chance (an item at 10%
// drops at 30% with 300%), 0 for none. The results hold three kinds of
// items: past them the game gives no more, as it does.
//
// Last, each weapon of the members fighting grows: its gauge by 1, 15 to
// full, and once full one of its five attributes not at its maximum, drawn
// at random, by 1 (the weapon is complete when all are). `weapon_growth`
// multiplies those 1s, 300 giving 3 (whole steps; what passes a maximum is
// lost, as the setters clamp).
//
// A character's action gauge refills in CharaActionGaugeRegen (0x3B6490, a
// virtual UnitBaseUpdate calls each frame with the time step, f12): a rate
// for what the character is doing times the step. `action_gauge` scales the
// step for the members of the party fighting (in the battle bench, the only
// ones it ran for).
//
// As a random battle is set up (CharaSysEncounterSetupMaybe, 0x3A4440), the
// game draws whether it comes with a Challenge: a chance in percent from a
// table (0, 1, 10, 50 or 100), picked by the area's encounter record, 0 when
// the party's average level is above the record's or before the story has
// shown Challenges (flag 0x3E9). `challenge_chance` divides the draw (the
// RandFloat returning to 0x3A4E78), multiplying the chance as `item_drops`
// does; `challenges_any_level` puts the table's chance back at the flag's
// test (StateFlagTest, from 0x3A4E64), after the level's, so the party's
// level stops mattering and the flag still does.
//
// Setting a trap (CageRecRollCatchesMaybe, 0x3E8510) decides then which
// insects come to it and when; each one is caught when 100 times a
// RandFloat (the call returning to 0x3E89F4) is at most its chance for that
// trap, less 30 for a bait it does not like, and otherwise gets away,
// leaving the trap empty. `insects_never_escape` makes that draw 0: every
// insect that comes is caught, on traps set from then on. An insect the
// trap cannot catch at all (a chance of 0) still never comes.
namespace rg::battlerates
{

// After loadELF().
void install(PS2Runtime &runtime);

// Percentages of the game's.
void setEncounterRate(int percent);
void setExperience(int percent);
void setMoney(int percent);
void setActionGauge(int percent);
void setItemDrops(int percent);
void setWeaponGrowth(int percent);
void setChallengeChance(int percent);

void setChallengesAnyLevel(bool on);
void setInsectsNeverEscape(bool on);

} // namespace rg::battlerates
