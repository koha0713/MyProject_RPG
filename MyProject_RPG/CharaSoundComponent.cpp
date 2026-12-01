#include "CharaSoundComponent.h"

#include <Windows.h>
#include <algorithm>

#include "SoundManager.h"
#include "SoundCategory.h"
#include "GameObject.h"
#include "TransformComponent.h"
#include "DebugUI.h"

//==================================================
// ライフサイクル
//==================================================

void CharaSoundComponent::Initialize()
{
    // Ownerの座標変数のアドレスを取得
    CacheOwnerPosition();
}

void CharaSoundComponent::Finalize()
{
    // ループ音源を停止
    Stop();

    // 座標参照を解除
    m_OwnerPos = nullptr;
}

void CharaSoundComponent::Update(uint64_t delta)
{
    (void)delta;

    //====================
    // LoopSE位置更新
    //====================

    if (!m_OwnerPos ||
        !m_SoundHandle.IsValid())
    {
        return;
    }

    // Ownerの最新座標をEmitterへ反映
    SOUND_MANAGER.SetEmitterPosition(
        m_SoundHandle,
        *m_OwnerPos);
}

//==================================================
// Play関数
//==================================================

void CharaSoundComponent::Play(CharaSoundType type)
{
    //====================
    // サウンドパス取得
    //====================

    const std::wstring* soundPath =
        GetSoundPath(type);

    // 無効な種類、またはパス未設定
    if (!soundPath || soundPath->empty())
    {
        return;
    }

    //====================
    // Owner座標確認
    //====================

    // 座標未取得の場合のみ再取得する
    if (!m_OwnerPos && !CacheOwnerPosition())
    {
        OutputDebugStringA(
            "[CharaSoundComponent] Owner position not found.\n");

        return;
    }

    //====================
    // ループ音源判定
    //====================

    // 現在は移動音源のみループ再生
    const bool isLoop =
        type == CharaSoundType::Move;

    // ループ音源の多重再生を防止
    if (isLoop && IsLoopPlaying())
    {
        return;
    }

    //====================
    // サウンド再生
    //====================

    const SoundHandle handle =
        SOUND_MANAGER.Play3D(
            *soundPath,
            *m_OwnerPos,
            isLoop,
            SOUND_VOLUME,
            SoundCategory::SE,
            DISTANCE_SCALER);

    // 再生結果の確認
    if (!handle.IsValid())
    {
        OutputDebugStringA(
            "[CharaSoundComponent] Play3D failed.\n");

        OutputDebugStringW(soundPath->c_str());
        OutputDebugStringW(L"\n");

        return;
    }

    //====================
    // Handle管理
    //====================

    // ループ音源のみHandleを保持する
    // OneShot音源はSoundManager側で管理する
    if (isLoop)
    {
        m_SoundHandle = handle;
    }
}

void CharaSoundComponent::Stop()
{
    // 有効なHandleを保持している場合のみ停止
    if (m_SoundHandle.IsValid())
    {
        SOUND_MANAGER.Stop(m_SoundHandle);
    }

    // Handleを初期化
    m_SoundHandle = {};
}

bool CharaSoundComponent::IsLoopPlaying() const
{
    // Handleが無効なら未再生
    if (!m_SoundHandle.IsValid())
    {
        return false;
    }

    // SoundManager側の再生状態を確認
    return SOUND_MANAGER.IsPlaying(m_SoundHandle);
}

//==================================================
// Set関数
//==================================================

void CharaSoundComponent::SetSoundPath(
    CharaSoundType type,
    const std::wstring& path)
{
    // 設定対象のサウンドパスを取得
    std::wstring* soundPath =
        GetSoundPath(type);

    if (soundPath)
    {
        *soundPath = path;
    }
}

void CharaSoundComponent::SetAllSoundPath(
    const std::vector<std::wstring>& pathList)
{
    // サウンド種類の設定順序
    constexpr CharaSoundType soundTypes[] =
    {
        CharaSoundType::Idle,
        CharaSoundType::Move,
        CharaSoundType::Attack,
        CharaSoundType::Skill_1,
        CharaSoundType::Skill_2,
        CharaSoundType::Ultimate
    };

    // 必要なサウンドパス数
    constexpr size_t soundCount =
        _countof(soundTypes);

    // パスが不足している場合は設定しない
    if (pathList.size() < soundCount)
    {
        OutputDebugStringA(
            "[CharaSoundComponent] Insufficient sound paths.\n");

        return;
    }

    // 各サウンドパスを設定
    for (size_t i = 0; i < soundCount; ++i)
    {
        SetSoundPath(
            soundTypes[i],
            pathList[i]);
    }
}

//==================================================
// 内部関数
//==================================================

bool CharaSoundComponent::CacheOwnerPosition()
{
    // 座標参照先を初期化
    m_OwnerPos = nullptr;

    // Owner取得
    const GameObject* owner = GetOwner();

    if (!owner)
    {
        return false;
    }

    // TransformComponent取得
    const TransformComponent* transform =
        owner->GetComponent<TransformComponent>();

    if (!transform)
    {
        return false;
    }

    // Transform内部の座標変数を直接参照する
    m_OwnerPos = &transform->GetPosition();

    return true;
}

std::wstring* CharaSoundComponent::GetSoundPath(
    CharaSoundType type)
{
    // サウンド種類に対応するメンバ変数を返す
    switch (type)
    {
    case CharaSoundType::Idle:
        return &m_Idle_SoundPath;

    case CharaSoundType::Move:
        return &m_Move_SoundPath;

    case CharaSoundType::Attack:
        return &m_Attack_SoundPath;

    case CharaSoundType::Skill_1:
        return &m_Skill_1_SoundPath;

    case CharaSoundType::Skill_2:
        return &m_Skill_2_SoundPath;

    case CharaSoundType::Ultimate:
        return &m_Ultimate_SoundPath;

    default:
        return nullptr;
    }
}

//==================================================
// Debug UI
//==================================================

void CharaSoundComponent::DrawDebugUI()
{
#ifdef _DEBUG

    // Component間のImGui ID重複を防止
    ImGui::PushID(this);

    //====================
    // 表示設定
    //====================

    const ImVec4 green =
        ImVec4(0.3f, 1.0f, 0.3f, 1.0f);

    const ImVec4 red =
        ImVec4(1.0f, 0.3f, 0.3f, 1.0f);

    const ImVec4 gray =
        ImVec4(0.6f, 0.6f, 0.6f, 1.0f);

    const bool isPlaying = IsLoopPlaying();

    // サウンド情報
    struct SoundInfo
    {
        const char* Name;
        CharaSoundType Type;
    };

    constexpr SoundInfo soundList[] =
    {
        { "IDLE",     CharaSoundType::Idle     },
        { "MOVE",     CharaSoundType::Move     },
        { "ATTACK",   CharaSoundType::Attack   },
        { "SKILL 1",  CharaSoundType::Skill_1  },
        { "SKILL 2",  CharaSoundType::Skill_2  },
        { "ULTIMATE", CharaSoundType::Ultimate }
    };

    //==================================================
    // Component状態
    //==================================================

    if (ImGui::CollapsingHeader(
        "Component Status",
        ImGuiTreeNodeFlags_DefaultOpen))
    {
        // 座標取得状態
        ImGui::TextColored(
            m_OwnerPos ? green : red,
            "Owner Position : %s",
            m_OwnerPos ? "Valid" : "Invalid");

        // Ownerの現在座標
        if (m_OwnerPos)
        {
            ImGui::Text(
                "X : %.2f  Y : %.2f  Z : %.2f",
                m_OwnerPos->x,
                m_OwnerPos->y,
                m_OwnerPos->z);
        }

        // 座標取得失敗時の再取得
        if (!m_OwnerPos)
        {
            if (ImGui::Button("Retry Get Position"))
            {
                CacheOwnerPosition();
            }
        }

        ImGui::Separator();

        // ループ音源の再生状態
        ImGui::TextColored(
            isPlaying ? green : gray,
            "Loop SE : %s",
            isPlaying ? "Playing" : "Stopped");

        // Handle情報
        ImGui::Text(
            "Handle ID : %llu",
            static_cast<unsigned long long>(
                m_SoundHandle.Id));

        ImGui::Text(
            "Handle : %s",
            m_SoundHandle.IsValid()
            ? "Valid"
            : "Invalid");

        ImGui::Separator();

        // 音量設定
        ImGui::Text(
            "Volume : %.2f",
            SOUND_VOLUME);

        ImGui::Text(
            "Master Volume : %.2f",
            SOUND_MANAGER.GetMasterVolume());

        ImGui::Text(
            "SE Volume : %.2f",
            SOUND_MANAGER.GetCategoryVolume(
                SoundCategory::SE));

        ImGui::Text(
            "Distance Scaler : %.2f",
            DISTANCE_SCALER);
    }

    ImGui::Separator();

    //==================================================
    // サウンド再生テスト
    //==================================================

    if (ImGui::CollapsingHeader(
        "Sound Playback",
        ImGuiTreeNodeFlags_DefaultOpen))
    {
        // ボタンを1行に3つ配置する
        const float spacing =
            ImGui::GetStyle().ItemSpacing.x;

        const float buttonWidth =
            (std::max)(
                (ImGui::GetContentRegionAvail().x
                    - spacing * 2.0f) / 3.0f,
                1.0f);

        const ImVec2 buttonSize(
            buttonWidth,
            30.0f);

        // 各サウンドの再生ボタン
        for (size_t i = 0; i < _countof(soundList); ++i)
        {
            const auto& sound = soundList[i];

            // 3つごとに改行
            if (i % 3 != 0)
            {
                ImGui::SameLine();
            }

            // 移動音源の再生中は緑色で表示
            const bool highlight =
                sound.Type == CharaSoundType::Move &&
                isPlaying;

            if (highlight)
            {
                ImGui::PushStyleColor(
                    ImGuiCol_Button,
                    ImVec4(0.15f, 0.5f, 0.2f, 1.0f));
            }

            const bool pressed =
                ImGui::Button(
                    sound.Name,
                    buttonSize);

            if (highlight)
            {
                ImGui::PopStyleColor();
            }

            if (pressed)
            {
                Play(sound.Type);
            }
        }

        ImGui::Spacing();

        //====================
        // ループ音源停止
        //====================

        ImGui::BeginDisabled(!isPlaying);

        ImGui::PushStyleColor(
            ImGuiCol_Button,
            ImVec4(0.6f, 0.15f, 0.15f, 1.0f));

        if (ImGui::Button(
            "STOP LOOP SOUND",
            ImVec2(-1.0f, 30.0f)))
        {
            Stop();
        }

        ImGui::PopStyleColor();

        ImGui::EndDisabled();
    }

    ImGui::Separator();

    //==================================================
    // サウンドパス確認
    //==================================================

    if (ImGui::CollapsingHeader("Sound Path List"))
    {
        for (const auto& sound : soundList)
        {
            ImGui::PushID(sound.Name);

            const std::wstring* path =
                GetSoundPath(sound.Type);

            const bool hasPath =
                path && !path->empty();

            ImGui::Text("%s", sound.Name);
            ImGui::SameLine();

            // パス設定状態
            ImGui::TextColored(
                hasPath ? green : red,
                hasPath ? "[SET]" : "[NOT SET]");

            if (hasPath)
            {
                // UTF-16からUTF-8へ変換
                const int size =
                    WideCharToMultiByte(
                        CP_UTF8,
                        0,
                        path->c_str(),
                        -1,
                        nullptr,
                        0,
                        nullptr,
                        nullptr);

                if (size > 0)
                {
                    std::string utf8Path(size, '\0');

                    const int result =
                        WideCharToMultiByte(
                            CP_UTF8,
                            0,
                            path->c_str(),
                            -1,
                            utf8Path.data(),
                            size,
                            nullptr,
                            nullptr);

                    if (result > 0)
                    {
                        // 長いパスは折り返して表示
                        ImGui::TextWrapped(
                            "%s",
                            utf8Path.c_str());
                    }
                }

                // 個別再生テスト
                if (ImGui::Button("Play"))
                {
                    Play(sound.Type);
                }

                ImGui::SameLine();

                // WAV形式の確認
                if (ImGui::Button("Check Format"))
                {
                    const auto data =
                        SOUND_MANAGER.LoadSound(*path);

                    if (data)
                    {
                        OutputDebugStringW(path->c_str());
                        OutputDebugStringW(L"\n");

                        if (data->Format.nChannels == 1)
                        {
                            OutputDebugStringA(
                                "[Sound] Mono WAV.\n");
                        }
                        else
                        {
                            OutputDebugStringA(
                                "[Sound] Not Mono WAV.\n");
                        }
                    }
                    else
                    {
                        OutputDebugStringA(
                            "[Sound] WAV Load failed.\n");
                    }
                }
            }

            ImGui::Separator();
            ImGui::PopID();
        }
    }

    ImGui::PopID();

#endif
}