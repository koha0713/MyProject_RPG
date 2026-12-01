#pragma once

/**
 * @file CharaSoundComponent.h
 * @brief キャラクターのサウンドを管理するComponent
 */

#include <string>
#include <vector>
#include <cstdint>

#include "Component.h"
#include "SoundHandle.h"
#include "CommonType.h"

 /**
  * @brief キャラクターのサウンド種類
  */
enum class CharaSoundType
{
    None,
    Idle,
    Move,
    Attack,
    Skill_1,
    Skill_2,
    Ultimate
};

/**
 * @brief キャラクターのサウンドを管理するComponent
 *
 * @details
 * キャラクターの行動に対応する3Dサウンドを再生する。
 * ループ音源はOwnerの座標に追従する。
 *
 * OneShot音源の破棄はSoundManager側で行う。
 *
 * @warning
 * ・TransformComponentの後にAddComponentすること。
 * ・ループ音源の終了時にはStop()を呼び出すこと。
 * ・3DサウンドにはモノラルWAVを使用すること。
 */
class CharaSoundComponent
    : public Component
{
public:

    //====================
    // ライフサイクル
    //====================

    CharaSoundComponent() = default;
    ~CharaSoundComponent() override = default;

    void Initialize() override;
    void Finalize() override;
    void Update(uint64_t delta) override;

    //====================
    // Play関数
    //====================

    /**
     * @brief 種類を指定してサウンドを再生する
     * @param type 再生するサウンド種類
     *
     * @details
     * Moveはループ再生、それ以外はOneShot再生する。
     * SoundPathを設定してから呼び出すこと。
     */
    void Play(CharaSoundType type);

    /**
     * @brief 再生中のループ音源を停止する
     */
    void Stop();

    /**
     * @brief ループ音源が再生中か確認する
     * @return 再生中ならtrue
     */
    bool IsLoopPlaying() const;

    //====================
    // Set関数
    //====================

    /**
     * @brief 指定されたサウンドパスを設定する
     * @param type 設定するサウンド種類
     * @param path サウンドファイルパス
     */
    void SetSoundPath(
        CharaSoundType type,
        const std::wstring& path);

    /**
     * @brief 全てのサウンドパスを設定する
     * @param pathList サウンドパスのリスト
     *
     * @details
     * Noneを除いたCharaSoundTypeの順番で設定する。
     * Idle, Move, Attack, Skill_1, Skill_2, Ultimate
     */
    void SetAllSoundPath(
        const std::vector<std::wstring>& pathList);

    //====================
    // Debug
    //====================

    void DrawDebugUI() override;

    const char* GetComponentName() const override
    {
        return "CharaSoundComponent";
    }

private:

    //====================
    // 内部関数
    //====================

    /**
     * @brief Ownerの座標変数のアドレスを取得する
     * @return 取得成功時true
     */
    bool CacheOwnerPosition();

    /**
     * @brief 指定されたサウンドパスを取得する
     * @param type サウンド種類
     * @return サウンドパスへのポインタ
     * @note 無効な種類の場合はnullptrを返す
     */
    std::wstring* GetSoundPath(CharaSoundType type);

private:

    //====================
    // SoundPath
    //====================

#pragma region SoundPath

    // 待機
    std::wstring m_Idle_SoundPath;

    // 移動
    std::wstring m_Move_SoundPath;

    // 攻撃・スキル
    std::wstring m_Attack_SoundPath;
    std::wstring m_Skill_1_SoundPath;
    std::wstring m_Skill_2_SoundPath;
    std::wstring m_Ultimate_SoundPath;

#pragma endregion

    //====================
    // Transform
    //====================

    // Ownerの座標変数への読み取り専用・非所有ポインタ
    const Vector3* m_OwnerPos = nullptr;

    //====================
    // Playback
    //====================

    // 再生中のループ音源Handle
    SoundHandle m_SoundHandle = {};

    // 個別音量
    static constexpr float SOUND_VOLUME = 10.0f;

    // 距離減衰スケール
    static constexpr float DISTANCE_SCALER = 20.0f;

};