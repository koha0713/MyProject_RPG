#pragma once

#include "GameObject.h"

// 現行タグを戦闘時の陣営へ変換する。
enum class CombatFaction
{
    None,
    Party,
    Town,
    Monster
};

inline CombatFaction GetCombatFaction(Tag tag)
{
    switch (tag)
    {
    case Tag::Player: return CombatFaction::Party;
    case Tag::NPC:    return CombatFaction::Town;
    case Tag::Enemy:  return CombatFaction::Monster;
    default:          return CombatFaction::None;
    }
}

inline bool AreCombatHostile(CombatFaction source, CombatFaction target)
{
    return (source == CombatFaction::Monster &&
        (target == CombatFaction::Party || target == CombatFaction::Town)) ||
        (target == CombatFaction::Monster &&
            (source == CombatFaction::Party || source == CombatFaction::Town));
}