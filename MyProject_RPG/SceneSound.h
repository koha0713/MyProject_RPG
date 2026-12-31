#pragma once

#include <filesystem>
#include "SoundManager.h"

namespace SceneSound
{
    struct Clip
    {
        const wchar_t* Path;
        const wchar_t* Fallback = L"";
    };

    // 各イベントで実際に使用するWAV。3D用の足音・攻撃音はモノラルWAV。
    inline constexpr wchar_t DefaultClick[] = L"Assets/Sound/SE/決定ボタンを押す2.wav";
    inline constexpr wchar_t DefaultWalk[] = L"Assets/Sound/SE/Walk.wav";
    inline constexpr wchar_t DefaultAttack[] = L"Assets/Sound/SE/Battle/剣で斬る2.wav";

    inline constexpr Clip TitleHover{ L"Assets/Sound/SE/カーソル移動1.wav", DefaultClick };
    inline constexpr Clip TitleConfirm{ L"Assets/Sound/SE/決定ボタンを押す28.wav", DefaultClick };
    inline constexpr Clip UiHover{ L"Assets/Sound/SE/カーソル移動1.wav" };
    inline constexpr Clip UiClick{ L"Assets/Sound/SE/決定ボタンを押す2.wav", DefaultClick };
    inline constexpr Clip TownHover{ L"Assets/Sound/SE/カーソル移動1.wav", DefaultClick };
    inline constexpr Clip TownDestination{ L"Assets/Sound/SE/ピコッ.wav", DefaultClick };
    inline constexpr Clip TownWalk{ L"Assets/Sound/SE/Walk.wav" };
    inline constexpr Clip TownArrive{ L"Assets/Sound/SE/ペタッ.wav" };
    inline constexpr Clip TownEnter{ L"Assets/Sound/SE/決定ボタンを押す2.wav" };
    inline constexpr Clip TownDepart{ L"Assets/Sound/SE/決定ボタンを押す28.wav" };
    inline constexpr Clip QuestAccept{ L"Assets/Sound/SE/ペタッ.wav" };
    inline constexpr Clip QuestReport{ L"Assets/Sound/SE/金額表示.wav" };
    inline constexpr Clip InnRest{ L"Assets/Sound/SE/Battle/ステータス治療2.wav" };
    inline constexpr Clip Trade{ L"Assets/Sound/SE/お金を落とす2.wav" };
    inline constexpr Clip Rejected{ L"Assets/Sound/SE/ビープ音4.wav" };
    inline constexpr Clip LoadingLoop{ L"Assets/Sound/SE/風に揺れる草木1.wav", DefaultWalk };
    inline constexpr Clip LoadingComplete{ L"Assets/Sound/SE/パッ.wav" };
    inline constexpr Clip FieldRadial{ L"Assets/Sound/SE/パッ.wav" };
    inline constexpr Clip PlayerTurn{ L"Assets/Sound/SE/ピコッ.wav" };
    inline constexpr Clip EnemyTurn{ L"Assets/Sound/SE/ビープ音4.wav" };
    inline constexpr Clip FieldReturn{ L"Assets/Sound/SE/決定ボタンを押す28.wav", DefaultClick };
    inline constexpr Clip PlayerIdle{ L"" };
    inline constexpr Clip PlayerWalk{ L"Assets/Sound/SE/土の上を走る.wav", DefaultWalk };
    inline constexpr Clip PlayerAttack{ L"Assets/Sound/SE/Battle/剣で斬る2.wav", DefaultAttack };
    inline constexpr Clip PlayerSkill1{ L"Assets/Sound/SE/Battle/剣で斬る4.wav", DefaultAttack };
    inline constexpr Clip PlayerSkill2{ L"Assets/Sound/SE/Battle/剣で斬る5.wav", DefaultAttack };
    inline constexpr Clip PlayerUltimate{ L"Assets/Sound/SE/Battle/地震魔法2.wav", DefaultAttack };
    inline constexpr Clip EnemyAttack{ L"Assets/Sound/SE/Battle/ナイフで突き刺す1.wav" };
    inline constexpr Clip BattleHit{ L"Assets/Sound/SE/Battle/打撃1.wav" };
    inline constexpr Clip BattleDown{ L"Assets/Sound/SE/Battle/バタンと倒れる.wav" };

    // 音源がまだ配置されていないイベントは、ロード失敗を毎回出さずに通す。
    inline const wchar_t* Resolve(const Clip& clip)
    {
        std::error_code error;
        if (*clip.Path && std::filesystem::is_regular_file(clip.Path, error))
            return clip.Path;
        if (*clip.Fallback && std::filesystem::is_regular_file(clip.Fallback, error))
            return clip.Fallback;
        return L"";
    }

    inline SoundHandle Play(const Clip& clip, float volume = 0.65f, bool loop = false)
    {
        const auto* path = Resolve(clip);
        return *path ? SOUND_MANAGER.Play2D(path, loop, volume, SoundCategory::SE) : SoundHandle{};
    }
}
