#pragma once

#include "ps2_runtime.h"

namespace rg::debug
{

// RG_FORCE_CHALLENGE=KIND[,MEMBER]: every random battle opens with a
// Challenge of that kind, to test one without waiting for the game's roll.
// The kinds, as the battle's banner words them (Salgin, four enemies):
//   1  "Finish in 36 seconds with Steve alone!"            9 s an enemy
//   2  "Finish in 24 seconds without abilities or items!"  6 s an enemy
//   3  "Finish without taking damage!"
//   4  "Defeat all enemies in 20 seconds!"                 5 s an enemy
//
// CharaSysEncounterSetupMaybe (0x3A4440) rolls it: a chance by the
// encounter group, none once the party's average level is above the
// group's or before story flag 0x3E9, then the group's own kind. Its
// descriptor goes to BattleSetupEncounter (0x3A3970) with the kind at +0x2C
// (0 for none) and, for kind 1, that member's character id at +0x2E (a
// character's +0xC); BattleSetupEncounter copies both into the battle and
// works out the time limit. The hook writes the two before it runs, at that
// call only (the one returning to 0x3A4FD0): the story's battles and the
// monster chests keep their own.
//
// MEMBER, for kind 1, is a character id: 0 Jaster, 1 Kisala, 2 Simon,
// 3 Steve, 4 Deego, 5 Jupis, 6 Lilika, 7 Zegram; one not in the party gets
// the banner all the same. Left out, it is the party's leader. MEMBER is
// taken as given: the game draws one at random among the members, the
// reserve too, who can lead and are free to (PartyGetSlotChara,
// CharaCanBeLeader), and none of that is checked. BattleSetupEncounter still
// turns it to 0, Jaster, against some enemy groups, as it does with the
// game's own.
//
// The Challenge counts in the play records as one started, as
// BattleSetupEncounter does, but the count by member
// (PlayStatBumpMemberChallengeStartedMaybe, before the call) is left as
// rolled: a kind 1 the game rolled and the forcing replaced stays counted
// for its member, and a forced kind 1 won counts cleared for a member it was
// never started for. Each forcing is logged as a [challenge] line with what
// the battle got, read once BattleSetupEncounter has returned, kind 1's with
// the ids of the members fighting.
void installForcedChallenge(PS2Runtime &runtime);

} // namespace rg::debug
