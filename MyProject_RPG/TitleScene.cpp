#include "TitleScene.h"
#include "SceneSound.h"
#include "SaveManager.h"
#include "InputManager.h"
#include "QuestManager.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <vector>

#include <Windows.h>

#include "AnimatorComponent.h"
#include "AudioSourceComponent.h"
#include "CameraComponent.h"
#include "FontRenderer.h"
#include "GrassRendererComponent.h"
#include "ModelComponent.h"
#include "Renderer.h"
#include "ResourceManager.h"
#include "SceneManager.h"
#include "SpriteRenderer.h"
#include "TerrainRendererComponent.h"
#include "TransformComponent.h"
#include "Texture.h"
#include "UIButtonComponent.h"
#include "UIRectComponent.h"
#include "UIImageComponent.h"
#include "UIFontComponent.h"
#include "Window.h"

namespace
{
    constexpr int MapWidth = 16;
    constexpr int MapHeight = 34;
    constexpr float CellSize = 2.0f;
    constexpr float FadeDuration = 0.8f;
    constexpr float FirstRow = 5.5f;
    constexpr float FinalRow = 30.0f;
    constexpr float RowsPerSecond = 0.96f;
    constexpr float LoopFadeSeconds = 0.34f;
    constexpr float EncounterSeconds = 3.45f;
    constexpr float Pi = 3.14159265359f;

    constexpr wchar_t TitleText[] = L"グリッド・アドベンチャー";
    // 日本語と区切り線はUnicodeエスケープで記述する。
    constexpr wchar_t SubtitleText[] =
        L"\u2015 \u307E\u3060\u898B\u306C\u4E16\u754C\u3092\u3001"
        L"\u6B69\u3044\u3066\u3044\u304F \u2015";

    // 配置は1280x720基準。入力座標と描画座標に同じ倍率を使う。
    struct MenuLayout
    {
        float ScaleX;
        float ScaleY;

        Vector2 Point(float x, float y) const
        {
            return { x * ScaleX, y * ScaleY };
        }

        float Font(float size) const
        {
            return size * (std::min)(ScaleX, ScaleY);
        }
    };

    MenuLayout GetMenuLayout()
    {
        return {
            static_cast<float>(Window::GetWidth()) / 1280.0f,
            static_cast<float>(Window::GetHeight()) / 720.0f
        };
    }

    // 地形と旅人のルートは同じ道路定義を使用する。
    constexpr int RoadFirstColumn(int row)
    {
        // 長い道に緩い曲がりを作る。地形と隊列は同じ定義を参照する。
        if (row < 9)  return 7;
        if (row < 15) return 8;
        if (row < 21) return 9;
        if (row < 27) return 8;
        return 7;
    }

    void FaceDirection(TransformComponent& transform, const Vector3& direction)
    {
        if (direction.x != 0.0f || direction.z != 0.0f)
        {
            auto rotation = transform.GetRotation();
            rotation.y = std::atan2(direction.x, direction.z);
            transform.SetRotation(rotation);
        }
    }

    void PlayClip(GameObject* actor, bool loop, std::initializer_list<AnimationID> clips)
    {
        auto* animator = actor ? actor->GetComponent<AnimatorComponent>() : nullptr;
        if (!animator)
        {
            return;
        }

        // クリップ名は登録済みIDから選び、モデルごとの不足に備える。
        for (const auto clip : clips)
        {
            if (animator->HasAnimation(clip))
            {
                animator->PlayAnimation(clip, loop, 0.10f);
                return;
            }
        }
    }

    UIButtonComponent* GetButton(GameObject* object)
    {
        return object ? object->GetComponent<UIButtonComponent>() : nullptr;
    }

    // 外部画像なしで矩形・グラデーションを描くための小さなテクスチャ。
    bool CreateStripTexture(
        const std::uint32_t* pixels,
        UINT width,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& out,
        UINT height = 1)
    {
        auto* device = Renderer::GetDevice();
        if (!device)
        {
            return false;
        }

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA data{};
        data.pSysMem = pixels;
        data.SysMemPitch = width * sizeof(std::uint32_t);

        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        if (FAILED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())))
        {
            return false;
        }

        return SUCCEEDED(device->CreateShaderResourceView(
            texture.Get(), nullptr, out.ReleaseAndGetAddressOf()));
    }
}

void TitleScene::Initialize()
{
    m_State = TitleSceneState::Idle;
    m_WorldTime = 0.0f;
    m_TransitionTime = 0.0f;
    m_JourneyPhase = JourneyPhase::Walking;
    m_WorldFade = 0.0f;

    if (!CreateUITextures())
    {
        OutputDebugStringA("[TitleScene] UI texture creation failed.\n");
    }

    if (!CreateDistantScenery())
    {
        OutputDebugStringA("[TitleScene] Distant scenery creation failed.\n");
    }

    CreateWorld();
    CreateTitleLogo();
    m_StartButton = CreateButton("TitleStart");
    m_ContinueButton = CreateButton("TitleContinue");
    GetButton(m_ContinueButton)->SetEnabled(SAVE_MANAGER.HasSaveData());
    m_LoadFailed = false;
    m_ExitButton = CreateButton("TitleExit");
    LayoutButtons();
    CreateAudio();

    // モデル、Grid座標、再生クリップを設定してから初期化する。
    m_Objects.Initialize();
    ResetJourney();
    UpdateCamera();

    if (m_Bgm)
    {
        m_Bgm->Play();
    }
}

void TitleScene::Finalize()
{
    // Grass/Terrainの参照先は、それを使うComponentの後に解放する。
    m_Objects.Clear();
    m_TitleLogoDecoration = nullptr;
    m_TitleSubtitle = nullptr;
    m_TitleLetters.fill(nullptr);
    m_VisibleTexture.Finalize();
    m_VisibleMap.Clear();
    m_TerrainData.Clear();
    m_Grid.Finalize();

    m_SolidTexture.Reset();
    m_LeftGradient.Reset();
    m_SkyGradient.Reset();
    for (auto& layer : m_DistantSceneryLayers)
    {
        layer.Reset();
    }
    m_Party.fill(nullptr);

    m_Camera = nullptr;
    m_Terrain = nullptr;
    m_Enemy = nullptr;
    m_Tree = nullptr;
    m_StartButton = nullptr;
    m_ContinueButton = nullptr;
    m_ExitButton = nullptr;
    m_HoveredButton = nullptr;
    m_Bgm = nullptr;

}

GameObject* TitleScene::CreateModel(
    const char* name,
    const char* modelPath,
    const char* texturePath,
    const Vector3& position,
    float scale)
{
    auto* object = m_Objects.Create<GameObject>();
    object->SetName(name);
    object->SetTag(Tag::Stage);

    auto* transform = object->AddComponent<TransformComponent>();
    transform->SetPosition(position);
    transform->SetScale(scale);

    auto* model = object->AddComponent<ModelComponent>();
    if (!model->SetModel(modelPath))
    {
        object->Destroy();
        return nullptr;
    }

    // 建物など、モデル自身のマテリアルを使う場合は未指定にする。
    if (texturePath)
    {
        model->SetTexture(0, texturePath);
    }

    return object;
}

void TitleScene::CreateWorld()
{
    auto* cameraObject = m_Objects.Create<GameObject>();
    cameraObject->SetName("TitleCamera");
    cameraObject->AddComponent<TransformComponent>();

    m_Camera = cameraObject->AddComponent<CameraComponent>();
    m_Camera->SetFieldOfView(48.0f);
    m_Camera->SetFarClip(100.0f);

    DirectionalLight sun;
    sun.Direction = Vector3(-0.55f, -0.95f, 0.45f);
    sun.LightColor = Color(1.0f, 0.95f, 0.82f, 1.0f);
    sun.Intensity = 0.98f;
    Renderer::SetDirectionalLight(sun);
    Renderer::SetAmbientLight(Color(0.36f, 0.38f, 0.42f, 1.0f));

    if (!m_Grid.Initialize(MapWidth, MapHeight, CellSize))
    {
        return;
    }

    // 小規模なGrass/Dirtマップを組み、中央右へ続く土の道を作る。
    for (int y = 0; y < MapHeight; ++y)
    {
        // 手前から中景までは直線。NPCの歩行区間を過ぎてから右へ曲げる。
        const int roadX = RoadFirstColumn(y);
        for (int x = 0; x < MapWidth; ++x)
        {
            TerrainCellData cell{};
            cell.Position = { x, y };
            cell.Type = (x == roadX || x == roadX + 1)
                ? TerrainType::Dirt
                : TerrainType::Grass;
            cell.VisualSeed = static_cast<std::uint32_t>(y * MapWidth + x + 1);
            m_TerrainData.Cells.push_back(cell);
        }
    }

    auto* terrainObject = m_Objects.Create<GameObject>();
    terrainObject->SetName("TitleTerrain");
    m_Terrain = terrainObject->AddComponent<TerrainRendererComponent>();
    m_Terrain->SetTerrainData(&m_TerrainData);
    m_Terrain->SetCellSize(CellSize);

    const auto grassTexture =
        RESOURCE_MANAGER.LoadTexture("Assets/Textures/Terrain/Grass01.png");
    const auto dirtTexture =
        RESOURCE_MANAGER.LoadTexture("Assets/Textures/Terrain/Sand01.png");
    const auto rockTexture =
        RESOURCE_MANAGER.LoadTexture("Assets/Textures/Terrain/Rock01.png");

    m_Terrain->SetTerrainTextures(
        grassTexture, dirtTexture, rockTexture, dirtTexture);

    const bool terrainBuilt = m_Terrain->BuildTerrain();
    if (!terrainBuilt)
    {
        OutputDebugStringA("[TitleScene] Terrain build failed.\n");
    }

    // 既存Grassシェーダー用に、全セルVisibleの固定テクスチャを渡す。
    // プレイヤー視界の計算や、毎フレームのアップロードは行わない。
    if (terrainBuilt &&
        m_VisibleMap.Initialize(m_TerrainData) &&
        m_VisibleTexture.Initialize(Renderer::GetDevice(), MapWidth, MapHeight))
    {
        for (const auto& cell : m_TerrainData.Cells)
        {
            m_VisibleMap.SetVisible(cell.Position);
        }

        if (m_VisibleTexture.Update(Renderer::GetDeviceContext(), m_VisibleMap))
        {
            auto* grassObject = m_Objects.Create<GameObject>();
            grassObject->SetName("TitleGrass");
            auto* grass = grassObject->AddComponent<GrassRendererComponent>();

            grass->SetCellSize(CellSize);
            grass->SetTerrainData(&m_TerrainData);
            grass->SetVisibilityMap(&m_VisibleMap);
            grass->SetVisibilityTexture(&m_VisibleTexture);
            grass->SetGrassTexture(
                RESOURCE_MANAGER.LoadTexture("Assets/Textures/Terrain/GrassBlade.png"));
            grass->BuildGrass(m_Terrain->GetChunks());
        }
    }

    // FBXを追加するときは、この表にパスと配置を1行追加する。
    struct Scenery
    {
        const char* Name;
        const char* Model;
        const char* Texture;
        const char* SecondTexture;
        GridPosition Cell;
        float Scale;
        float Pitch;
        float Yaw;
    };

    const Scenery scenery[] =
    {
        // 道の奥側。家と木を少しずらし、屋根と樹冠を重ねすぎない。
        {"TitleHouse", "Assets/Models/field/House_2.fbx",
         nullptr, nullptr, {6, 10}, 2.0f, -1.6f, -1.6f},

        {"TitleForest", "Assets/Models/Nature/NormalTree_1.fbx",
         "Assets/Models/Nature/BirchTree_Bark.png",
         "Assets/Models/Nature/Grass.png", {5, 12}, 1.0f, -1.6f, 0.0f},

        {"TitleRock", "Assets/Models/Nature/Rock_1.fbx",
         "Assets/Models/Nature/Rocks.png",
         nullptr, {5, 5}, 2.0f, -1.6f, 0.0f},

         // 中盤〜後半にも見せ場を置き、横追従で背景に変化を出す。
         {"TitleTreeMiddle", "Assets/Models/Nature/NormalTree_1.fbx",
          "Assets/Models/Nature/BirchTree_Bark.png",
          "Assets/Models/Nature/Grass.png", {6, 17}, 0.85f, -1.6f, 0.5f},

         {"TitleWaysideHouse", "Assets/Models/field/House_1.fbx",
          nullptr, nullptr, {5, 23}, 2.0f, -1.6f, 0.25f},

         {"TitleTreeLate", "Assets/Models/Nature/NormalTree_1.fbx",
          "Assets/Models/Nature/BirchTree_Bark.png",
          "Assets/Models/Nature/Grass.png", {5, 26}, 1.15f, -1.6f, -0.4f},

         {"TitleRockLate", "Assets/Models/Nature/Rock_2.fbx",
          "Assets/Models/Nature/Rocks.png",
          nullptr, {7, 24}, 2.0f, -1.6f, 0.5f},

          // 目隠し用。道より+X側に置き、カメラとの間に幹を入れる。
          {"TitleLoopEndTree", "Assets/Models/Nature/MapleTree_1.fbx",
           "Assets/Models/Nature/MapleTree_Bark.png",
           "Assets/Models/Nature/MapleTree_Leaves.png", {11, 31}, 2.2f, -1.6f, 0.0f},

           // 目隠し用。道より+X側に置き、カメラとの間に幹を入れる。
          {"TitleLoopEndRock", "Assets/Models/Nature/Rock_3.fbx",
           "Assets/Models/Nature/Rocks.png",
           nullptr, {12, 32}, 4.0f, -1.6f, 0.0f},


           // 暗転明けにも前景を置き、移動再開時に木の脇から出てくる構図にする。
           {"TitleLoopStartTree", "Assets/Models/Nature/MapleTree_1.fbx",
            "Assets/Models/Nature/MapleTree_Bark.png",
            "Assets/Models/Nature/MapleTree_Leaves.png", {11, 6}, 1.75f, -1.6f, 0.3f}
    };

    for (const auto& item : scenery)
    {
        auto* object = CreateModel(item.Name, item.Model, item.Texture,
            m_Grid.GridToWorld(item.Cell), item.Scale);
        if (!object)
        {
            continue;
        }

        object->GetComponent<TransformComponent>()->SetRotation(
            item.Pitch, item.Yaw, 0.0f);
        if (std::string_view(item.Name) == "TitleForest")
        {
            m_Tree = object->GetComponent<TransformComponent>();
        }
        if (item.SecondTexture)
        {
            object->GetComponent<ModelComponent>()->SetTexture(1, item.SecondTexture);
        }
        m_Grid.SetCellType(item.Cell, GridCellType::Blocked);
    }

    // 本編で使っているモデルから、先頭・中衛・後衛を作る。
    m_Party[0] = CreateModel(
        "TitleWarrior", "Assets/Models/Character/Player/Warrior.fbx",
        "Assets/Models/Character/Player/Warrior_Texture.png",
        RoadPosition(FirstRow), 0.01f);
    if (m_Party[0])
    {
        m_Party[0]->GetComponent<ModelComponent>()->SetTexture(
            1, "Assets/Models/Character/Player/Warrior_Sword_Texture.png");
    }

    m_Party[1] = CreateModel(
        "TitleRanger", "Assets/Models/Character/Player/Ranger.fbx",
        "Assets/Models/Character/Player/Ranger_Texture.png",
        RoadPosition(FirstRow - 0.83f), 0.01f);
    if (m_Party[1])
    {
        m_Party[1]->GetComponent<ModelComponent>()->SetTexture(
            1, "Assets/Models/Character/Player/Ranger_Bow_Texture.png");
    }

    m_Party[2] = CreateModel(
        "TitleWizard", "Assets/Models/Character/Player/Wizard.fbx",
        "Assets/Models/Character/Player/Wizard_Texture.png",
        RoadPosition(FirstRow - 1.66f), 0.01f);

    m_Enemy = CreateModel(
        "TitleMonster", "Assets/Models/Enemy/Big_FBX/Bunny.fbx",
        "Assets/Models/Enemy/Atlas_Monsters.png",
        RoadPosition(FirstRow), 0.01f);
}

void TitleScene::UpdateCamera()
{
    if (!m_Camera)
    {
        return;
    }

    auto* transform = m_Camera->GetOwner()->GetComponent<TransformComponent>();
    if (!transform)
    {
        return;
    }

    // 先頭より少し後ろを画面中央に置き、隊列を中央右に見せる。
    const Vector3 roadCenter = RoadPosition(m_LeadRow + 1.0f);
    const Vector3 target = roadCenter + Vector3(0.0f, 1.10f, 0.0f);

    // 進行方向はワールドZ。-X側から見ると画面上では左から右へ進む。
    constexpr float sideDistance = 10.0f;
    constexpr float cameraHeight = 2.3f;
    constexpr float bobAmplitude = 0.075f;
    constexpr float rowsPerBob = 0.62f;

    // 経過時間ではなく移動距離を使う。遭遇中は同じ高さで止まる。
    const float walkedRows = m_LeadRow - FirstRow;
    const float bob = bobAmplitude *
        std::sin(walkedRows * (2.0f * Pi / rowsPerBob));

    const Vector3 eye = roadCenter +
        Vector3(sideDistance, cameraHeight + bob, -0.25f);

    m_TitleView = Matrix4x4(DirectX::XMMatrixLookAtRH(
        eye, target, Vector3(0.0f, 1.0f, 0.0f)));

    transform->SetPosition(eye);

    // 影とTerrainの距離判定も、移動したカメラに追従させる。
    m_TitleShadowFocus = RoadPosition(m_LeadRow);
    if (m_Terrain)
    {
        m_Terrain->SetCameraPosition(eye);
    }
}

Vector3 TitleScene::RoadPosition(float row) const
{
    row = (std::clamp)(row, 0.0f, static_cast<float>(MapHeight - 1));
    const int before = static_cast<int>(row);
    const int after = (std::min)(before + 1, MapHeight - 1);
    const auto center = [this](int y)
        {
            const int x = RoadFirstColumn(y);
            return (m_Grid.GridToWorld({ x, y }) + m_Grid.GridToWorld({ x + 1, y })) * 0.5f;
        };

    // 同じ道路定義から各行の中心を補間する。
    const auto start = center(before);
    return start + (center(after) - start) * (row - before);
}

void TitleScene::UpdatePartyPositions()
{
    for (std::size_t i = 0; i < m_Party.size(); ++i)
    {
        if (!m_Party[i])
        {
            continue;
        }

        const float row = m_LeadRow - 0.83f * static_cast<float>(i);
        const auto center = RoadPosition(row);
        auto position = center;
        // 後続を少し左右にずらして、背後のメンバーも見えるようにする。
        position.x += i == 1 ? 0.32f : (i == 2 ? -0.32f : 0.0f);
        auto* transform = m_Party[i]->GetComponent<TransformComponent>();
        transform->SetPosition(position);
        FaceDirection(*transform, RoadPosition(row + 0.15f) - center);
    }
}

void TitleScene::ResetJourney()
{
    m_LeadRow = FirstRow;
    m_EncounterPlayed = false;
    m_EncounterTime = 0.0f;
    // 延長した道の中ほどで、毎周異なる地点に敵を出す。
    m_EncounterRow = 
        std::uniform_real_distribution<float>(12.0f, 19.0f)(m_Random);

    if (m_Enemy)
    {
        m_Enemy->SetActive(false);
    }

    UpdatePartyPositions();
    for (auto* actor : m_Party)
    {
        PlayClip(actor, true, { AnimationID::Walk, AnimationID::Run, AnimationID::Idle });
    }
}

void TitleScene::BeginEncounter()
{
    m_EncounterPlayed = true;
    if (!m_Party[0] || !m_Enemy)
    {
        return;
    }

    m_JourneyPhase = JourneyPhase::Encounter;
    m_EncounterTime = 0.0f;

    const auto leader = RoadPosition(m_LeadRow);
    m_EnemyStop = RoadPosition(m_LeadRow + 1.0f);
    m_EnemyStart = m_EnemyStop + Vector3(-3.1f, 0.0f, 0.15f);
    auto* transform = m_Enemy->GetComponent<TransformComponent>();
    transform->SetPosition(m_EnemyStart);
    FaceDirection(*transform, m_EnemyStop - m_EnemyStart);

    m_Enemy->SetActive(true);
    PlayClip(m_Enemy, true, { AnimationID::Walk, AnimationID::Idle });

    for (auto* actor : m_Party)
    {
        PlayClip(actor, true,
            { AnimationID::IdleWeapon, AnimationID::IdleAttacking, AnimationID::Idle });
        if (actor)
        {
            auto* partyTransform = actor->GetComponent<TransformComponent>();
            FaceDirection(*partyTransform, m_EnemyStop - partyTransform->GetPosition());
        }
    }

    FaceDirection(*m_Party[0]->GetComponent<TransformComponent>(), m_EnemyStop - leader);
}

void TitleScene::UpdateEncounter(float seconds)
{
    const float previous = m_EncounterTime;
    m_EncounterTime += seconds;

    const auto crossed = [previous, this](float at)
        {
            return previous < at && m_EncounterTime >= at;
        };

    constexpr float ApproachEnd = 0.62f;
    auto* enemyTransform = m_Enemy->GetComponent<TransformComponent>();
    if (previous < ApproachEnd)
    {
        const float t = (std::min)(m_EncounterTime / ApproachEnd, 1.0f);
        enemyTransform->SetPosition(m_EnemyStart + (m_EnemyStop - m_EnemyStart) * t);
    }

    if (crossed(ApproachEnd))
    {
        FaceDirection(*enemyTransform, RoadPosition(m_LeadRow) - m_EnemyStop);
        PlayClip(m_Enemy, false,
            { AnimationID::BiteFront, AnimationID::Punch, AnimationID::Weapon });
    }
    if (crossed(0.95f))
    {
        PlayClip(m_Party[0], false, { AnimationID::Damage2 });
    }
    if (crossed(1.27f))
    {
        PlayClip(m_Enemy, true, { AnimationID::Idle });
        PlayClip(m_Party[0], false,
            { AnimationID::Attack, AnimationID::AttackFast, AnimationID::Punch });
    }
    if (crossed(1.65f))
    {
        PlayClip(m_Enemy, false, { AnimationID::HitRecieve, AnimationID::HitReact });
    }
    if (crossed(2.03f))
    {
        PlayClip(m_Enemy, false, { AnimationID::Death });
        PlayClip(m_Party[0], true,
            { AnimationID::IdleWeapon, AnimationID::IdleAttacking, AnimationID::Idle });
    }

    if (m_EncounterTime >= EncounterSeconds)
    {
        // 退場は見た目の状態だけを切り替える。次周で再登場する。
        m_Enemy->SetActive(false);
        m_JourneyPhase = JourneyPhase::Walking;
        for (auto* actor : m_Party)
        {
            PlayClip(actor, true, { AnimationID::Walk, AnimationID::Run, AnimationID::Idle });
        }
    }
}

void TitleScene::UpdateWorld(float seconds)
{
    if (m_Tree)
    {
        // 幹を中心に、ごく小さく揺らす。
        auto rotation = m_Tree->GetRotation();
        rotation.z = 0.012f * std::sin(m_WorldTime * 1.8f);
        m_Tree->SetRotation(rotation);
    }

    switch (m_JourneyPhase)
    {
    case JourneyPhase::Walking:
        m_LeadRow = (std::min)(m_LeadRow + RowsPerSecond * seconds, FinalRow);
        UpdatePartyPositions();
        if (!m_EncounterPlayed && m_LeadRow >= m_EncounterRow)
        {
            BeginEncounter();
        }
        else if (m_LeadRow >= FinalRow)
        {
            m_JourneyPhase = JourneyPhase::FadeOut;
        }
        break;

    case JourneyPhase::Encounter:
        UpdateEncounter(seconds);
        break;

    case JourneyPhase::FadeOut:
        m_WorldFade = (std::min)(1.0f, m_WorldFade + seconds / LoopFadeSeconds);
        if (m_WorldFade >= 1.0f)
        {
            // 背景が完全に隠れた時点でだけ隊列を開始位置へ戻す。
            ResetJourney();
            m_JourneyPhase = JourneyPhase::FadeIn;
        }
        break;

    case JourneyPhase::FadeIn:
        m_WorldFade = (std::max)(0.0f, m_WorldFade - seconds / LoopFadeSeconds);
        if (m_WorldFade <= 0.0f)
        {
            m_JourneyPhase = JourneyPhase::Walking;
        }
        break;
    }
}

GameObject* TitleScene::CreateButton(const char* name)
{
    auto* object = m_Objects.Create<GameObject>();
    object->SetName(name);
    object->SetTag(Tag::UI);
    object->AddComponent<UIRectComponent>();
    object->AddComponent<UIButtonComponent>()->SetSoundEnabled(false);
    return object;
}

void TitleScene::LayoutButtons()
{
    const auto layout = GetMenuLayout();

    const auto place = [&layout](GameObject* object, float y)
        {
            auto* rect = object->GetComponent<UIRectComponent>();
            const auto pos = layout.Point(110.0f, y);
            const auto size = layout.Point(250.0f, 58.0f);

            // ホバーで見た目が伸縮しても、入力判定の矩形は固定する。
            rect->SetPosition(pos.x, pos.y);
            rect->SetSize(size.x, size.y);
        };

    place(m_StartButton, 330.0f);
    place(m_ContinueButton, 410.0f);
    place(m_ExitButton, 490.0f);
}

bool TitleScene::CreateUITextures()
{
    constexpr std::uint32_t white = 0xFFFFFFFFu;
    if (!CreateStripTexture(&white, 1, m_SolidTexture))
    {
        return false;
    }

    std::array<std::uint32_t, 64> gradient{};
    for (std::size_t i = 0; i < gradient.size(); ++i)
    {
        const float t = static_cast<float>(i)
            / static_cast<float>(gradient.size() - 1);
        const auto alpha = static_cast<std::uint32_t>(140.0f * (1.0f - t));
        gradient[i] = alpha << 24;
    }

    const bool leftGradientCreated = CreateStripTexture(
        gradient.data(), static_cast<UINT>(gradient.size()), m_LeftGradient);

    // 昼の空。地平線側を白に近づけて遠景の輪郭を柔らかくする。
    std::array<std::uint32_t, 64> sky{};
    for (std::size_t i = 0; i < sky.size(); ++i)
    {
        const float t = static_cast<float>(i)
            / static_cast<float>(sky.size() - 1);

        const auto r = static_cast<std::uint32_t>(91.0f + 130.0f * t);
        const auto g = static_cast<std::uint32_t>(151.0f + 81.0f * t);
        const auto b = static_cast<std::uint32_t>(217.0f + 29.0f * t);

        // DXGI_FORMAT_R8G8B8A8_UNORMのバイト順で格納する。
        sky[i] = r | (g << 8) | (b << 16) | 0xFF000000u;
    }

    const bool skyCreated = CreateStripTexture(
        sky.data(), 1, m_SkyGradient, static_cast<UINT>(sky.size()));

    return leftGradientCreated && skyCreated;
}

bool TitleScene::CreateDistantScenery()
{
    constexpr int Width = 640;
    constexpr int Height = 256;

    constexpr std::array<const char*, 3> layerPaths{
        "Assets/Textures/Title/Scenery_Far.png",
        "Assets/Textures/Title/Scenery_Middle.png",
        "Assets/Textures/Title/Scenery_Near.png"
    };

    // 3層で透明なバッファを使い回す。上側は空が透ける。
    std::vector<std::uint32_t> pixels(Width * Height, 0u);

    const auto drawRidge = [&pixels](const auto& points, std::uint32_t color)
        {
            for (int x = 0; x < Width; ++x)
            {
                const float sample = static_cast<float>(x) / (Width - 1)
                    * static_cast<float>(points.size() - 1);
                const auto left = static_cast<std::size_t>(sample);
                const auto right = (std::min)(left + 1, points.size() - 1);
                const float t = sample - static_cast<float>(left);
                const int top = static_cast<int>(
                    points[left] + (points[right] - points[left]) * t);

                for (int y = top; y < Height; ++y)
                {
                    pixels[y * Width + x] = color;
                }
            }
        };

    const auto fillRect = [&pixels](
        int left, int top, int right, int bottom, std::uint32_t color)
        {
            for (int y = top; y < bottom; ++y)
            {
                for (int x = left; x < right; ++x)
                {
                    pixels[y * Width + x] = color;
                }
            }
        };

    bool allCreated = true;

    for (std::size_t layer = 0; layer < layerPaths.size(); ++layer)
    {
        // 層ごとにPNGを差し替えられる。
        if (::GetFileAttributesA(layerPaths[layer]) != INVALID_FILE_ATTRIBUTES)
        {
            const auto texture = RESOURCE_MANAGER.LoadTexture(layerPaths[layer]);
            if (texture && texture->GetShaderResourceView())
            {
                m_DistantSceneryLayers[layer] = texture->GetShaderResourceView();
                continue;
            }
        }

        std::fill(pixels.begin(), pixels.end(), 0u);

        if (layer == 0)
        {
            // 遠い山。昼の空になじむ淡い青灰色。
            constexpr std::array<int, 13> ridge{
                175, 163, 174, 143, 160, 132, 150,
                123, 142, 110, 140, 116, 152
            };
            drawRidge(ridge, 0xFFC1AB97u);
        }
        else if (layer == 1)
        {
            // 中景の丘。その稜線に城壁と塔を載せる。
            constexpr std::array<int, 13> ridge{
                202, 189, 199, 177, 192, 174, 183,
                166, 181, 159, 158, 170, 181
            };
            drawRidge(ridge, 0xFFAA927Du);

            constexpr std::uint32_t castleColor = 0xFF937864u;
            fillRect(484, 136, 548, 175, castleColor);

            for (const auto tower : {
                GridPosition{493, 112},
                GridPosition{516, 92},
                GridPosition{539, 108} })
            {
                fillRect(tower.X - 6, tower.Y + 12,
                    tower.X + 7, 175, castleColor);

                for (int row = 0; row < 12; ++row)
                {
                    const int half = row / 2;
                    fillRect(tower.X - half, tower.Y + row,
                        tower.X + half + 1, tower.Y + row + 1, castleColor);
                }
            }
        }
        else
        {
            // 手前の木立。低めに描いて城と山の稜線を残す。
            constexpr std::array<int, 17> ridge{
                219, 207, 216, 201, 210, 217, 205, 214, 202,
                215, 207, 201, 215, 204, 200, 213, 221
            };
            drawRidge(ridge, 0xFF747E63u);
        }

        if (!CreateStripTexture(
            pixels.data(), Width, m_DistantSceneryLayers[layer], Height))
        {
            allCreated = false;
        }
    }

    return allCreated;
}

void TitleScene::CreateAudio()
{
    auto* bgmObject = m_Objects.Create<GameObject>();
    bgmObject->SetName("TitleBGM");
    m_Bgm = bgmObject->AddComponent<AudioSourceComponent>();
    m_Bgm->SetSoundPath(L"Assets/Sound/BGM/Title_BGM.wav");
    m_Bgm->Set3D(false);
    m_Bgm->SetLoop(true);
    m_Bgm->SetVolume(1.0f);
    m_Bgm->SetCategory(SoundCategory::BGM);
}

void TitleScene::BeginTransition(TitleSceneState state)
{
    m_State = state;
    m_TransitionTime = 0.0f;
    m_HoveredButton = nullptr;

    GetButton(m_StartButton)->SetEnabled(false);
    GetButton(m_ContinueButton)->SetEnabled(false);
    GetButton(m_ExitButton)->SetEnabled(false);

    SceneSound::Play(SceneSound::TitleConfirm, 0.8f);
}

void TitleScene::Update(uint64_t delta)
{
    // 暗転したフレームをDrawで一度表示してから遷移する。
    if (m_State != TitleSceneState::Idle && m_TransitionTime >= FadeDuration)
    {
        if (m_State == TitleSceneState::Starting)
        {
            SceneManager::LoadScene("TownScene");
            return;
        }

        ::PostQuitMessage(0);
        return;
    }

    const float seconds = (std::min)(
        static_cast<float>(delta) / 1'000'000.0f, 0.1f);

    m_WorldTime += seconds;
    LayoutButtons();
    m_Objects.Update(delta);
    
    UpdateWorld(seconds);
    UpdateCamera();

    if (m_State != TitleSceneState::Idle)
    {
        m_TransitionTime = (std::min)(m_TransitionTime + seconds, FadeDuration);
        if (m_Bgm)
        {
            m_Bgm->SetVolume(1.0f - m_TransitionTime / FadeDuration);
        }
        return;
    }

    if (m_SaveSlotMode != SaveSlotMode::Closed)
    {
        UpdateSaveSlots();
        return;
    }

    if (GetButton(m_StartButton)->IsClicked())
    {
        OpenSaveSlots(SaveSlotMode::NewGame);
        return;
    }

    if (GetButton(m_ContinueButton)->IsClicked())
    {
        OpenSaveSlots(SaveSlotMode::Continue);
        return;
    }

    if (GetButton(m_ExitButton)->IsClicked())
    {
        BeginTransition(TitleSceneState::Exiting);
        return;
    }

    GameObject* hovered = nullptr;
    if (GetButton(m_StartButton)->IsHovered())
    {
        hovered = m_StartButton;
    }
    else if (GetButton(m_ContinueButton)->IsHovered())
    {
        hovered = m_ContinueButton;
    }
    else if (GetButton(m_ExitButton)->IsHovered())
    {
        hovered = m_ExitButton;
    }

    // ボタンに入った瞬間だけ、小音量で鳴らす。
    if (hovered != m_HoveredButton)
    {
        m_HoveredButton = hovered;
        if (hovered)
            SceneSound::Play(SceneSound::TitleHover, 0.16f);
    }
}

void TitleScene::OpenSaveSlots(SaveSlotMode mode)
{
    m_SaveSlotMode = mode;
    m_OverwriteSlot = 0;
    m_LoadFailed = false;
    for (int slot = 1; slot <= SaveManager::SlotCount; ++slot)
        m_SaveSlots[slot - 1] = SAVE_MANAGER.InspectSlot(slot);
    SceneSound::Play(SceneSound::TitleConfirm, 0.45f);
}

void TitleScene::UpdateSaveSlots()
{
    const auto layout = GetMenuLayout();
    const auto mouse = INPUT_MANAGER.GetMousePosition();
    const auto hit = [&](float y, float height)
    {
        const auto leftTop = layout.Point(382.0f, y);
        const auto rightBottom = layout.Point(898.0f, y + height);
        return mouse.x >= leftTop.x && mouse.x < rightBottom.x &&
            mouse.y >= leftTop.y && mouse.y < rightBottom.y;
    };
    const bool clicked = INPUT_MANAGER.IsMousePressed(MouseButton::Left);
    if (INPUT_MANAGER.IsKeyPressed(KeyCode::Escape) ||
        INPUT_MANAGER.IsMousePressed(MouseButton::Right) || (clicked && hit(562.0f, 44.0f)))
    {
        m_OverwriteSlot = 0;
        m_SaveSlotMode = SaveSlotMode::Closed;
        m_LoadFailed = false;
        return;
    }
    if (!clicked)
        return;

    int slot = 0;
    for (int index = 0; index < SaveManager::SlotCount; ++index)
    {
        if (hit(248.0f + 70.0f * index, 58.0f))
        {
            slot = index + 1;
            break;
        }
    }

    const bool confirmed = m_OverwriteSlot != 0 && hit(490.0f, 54.0f);
    if (confirmed)
        slot = m_OverwriteSlot;
    if (slot == 0)
        return;

    if (m_SaveSlotMode == SaveSlotMode::Continue)
    {
        if (!m_SaveSlots[slot - 1].Readable)
            return;
        m_LoadFailed = !SAVE_MANAGER.Load(slot);
    }
    else
    {
        if (m_SaveSlots[slot - 1].Occupied && !confirmed)
        {
            m_OverwriteSlot = slot;
            m_LoadFailed = false;
            return;
        }
        m_LoadFailed = !SAVE_MANAGER.NewGame(slot);
        if (!m_LoadFailed)
        {
            QUEST_MANAGER.Initialize();
            QUEST_MANAGER.EnsureOffers();
        }
    }

    if (m_LoadFailed)
        return;

    m_SaveSlotMode = SaveSlotMode::Closed;
    BeginTransition(TitleSceneState::Starting);
}

void TitleScene::DrawSaveSlots()
{
    const auto layout = GetMenuLayout();
    const auto mouse = INPUT_MANAGER.GetMousePosition();
    const auto rect = [&](float x, float y, float w, float h, const Color& color)
    {
        SpriteRenderer::Draw(m_SolidTexture.Get(), layout.Point(x, y), layout.Point(w, h), color);
    };
    const auto button = [&](float y, float h, bool enabled)
    {
        const auto start = layout.Point(382.0f, y);
        const auto end = layout.Point(898.0f, y + h);
        const bool hovered = enabled && mouse.x >= start.x && mouse.x < end.x &&
            mouse.y >= start.y && mouse.y < end.y;
        rect(382.0f, y, 516.0f, h, hovered ? Color(0.38f, 0.29f, 0.18f, 1.0f) :
            Color(0.18f, 0.15f, 0.12f, 0.96f));
    };

    SpriteRenderer::Begin();
    rect(0, 0, 1280, 720, Color(0.02f, 0.02f, 0.02f, 0.55f));
    rect(350, 155, 580, 480, Color(0.09f, 0.08f, 0.07f, 0.98f));
    for (int i = 0; i < SaveManager::SlotCount; ++i)
        button(248.0f + i * 70.0f, 58.0f, m_SaveSlotMode == SaveSlotMode::NewGame || m_SaveSlots[i].Readable);
    if (m_OverwriteSlot != 0)
        button(490.0f, 54.0f, true);
    button(562.0f, 44.0f, true);
    SpriteRenderer::End();

    FontRenderer::Begin();
    const auto label = [&](const std::wstring& text, float x, float y, float size, bool enabled = true)
    {
        FontRenderer::DrawText(text, layout.Font(size), layout.Point(x, y), layout.Point(500, 42),
            enabled ? Color(1.0f, 0.92f, 0.74f, 1.0f) : Color(0.61f, 0.56f, 0.48f, 1.0f));
    };
    const bool continuing = m_SaveSlotMode == SaveSlotMode::Continue;
    label(continuing ? L"つづきから" : L"はじめから", 402, 185, 29);
    for (int i = 0; i < SaveManager::SlotCount; ++i)
    {
        const auto& slot = m_SaveSlots[i];
        const auto summary = slot.Readable ?
            L"第" + std::to_wstring(slot.Day) + L"日　" + std::to_wstring(slot.Gold) + L" G" :
            std::wstring(slot.Occupied ? L"読み込めないデータ" : L"空き");
        label(L"セーブ " + std::to_wstring(i + 1) + L"　" + summary, 404,
            261.0f + i * 70.0f, 22, !continuing || slot.Readable);
    }
    if (m_OverwriteSlot != 0)
        label(L"セーブ " + std::to_wstring(m_OverwriteSlot) + L" を上書きして始める", 404, 504, 22);
    label(L"戻る", 404, 572, 22);
    if (m_LoadFailed)
        label(continuing ? L"セーブを読み込めませんでした。" : L"セーブを作成できませんでした。",
            404, 611, 17);
    FontRenderer::End();
}

void TitleScene::CreateTitleLogo()
{
    m_TitleLogoDecoration = m_Objects.Create<GameObject>();
    m_TitleLogoDecoration->SetName("TitleLogoDecoration");
    m_TitleLogoDecoration->SetTag(Tag::UI);
    m_TitleLogoDecoration->AddComponent<UIRectComponent>();

    auto* image = m_TitleLogoDecoration->AddComponent<UIImageComponent>();
    image->SetTexture("Assets/Textures/Title/TitleFrame.png");

    const auto createText = [this](const std::string& name, const std::wstring& text)
        {
            auto* object = m_Objects.Create<GameObject>();
            object->SetName(name);
            object->SetTag(Tag::Font);
            object->AddComponent<UIRectComponent>();
            object->AddComponent<UIFontComponent>()->SetText(text);
            return object;
        };

    for (std::size_t i = 0; i < m_TitleLetters.size(); ++i)
    {
        m_TitleLetters[i] = createText(
            "TitleLogoLetter_" + std::to_string(i + 1),
            std::wstring(1, LogoTitle[i]));

        // 初期配置。文字間隔や個別の高さはImGuiで微調整できる。
        m_TitleLetterLayout[i] = { static_cast<float>(i) * 33.0f, 0.0f, 36.0f };
    }

    m_TitleSubtitle = createText("TitleSubtitle", SubtitleText);
}

void TitleScene::UpdateTitleLogoLayout(float opacity)
{
    const auto layout = GetMenuLayout();
    const float t = (std::clamp)(m_WorldTime / 0.8f, 0.0f, 1.0f);
    const float smoothT = t * t * (3.0f - 2.0f * t);
    const float alpha = opacity * smoothT;
    const float introOffsetY = 8.0f * (1.0f - smoothT);

    const auto setRect = [&layout](
        GameObject* object, float x, float y, float width, float height)
        {
            auto* rect = object->GetComponent<UIRectComponent>();
            const auto position = layout.Point(x, y);
            const auto size = layout.Point(width, height);
            rect->SetPosition(position.x, position.y);
            rect->SetSize(size.x, size.y);
        };

    setRect(m_TitleLogoDecoration,
        m_LogoDecorationPosition.x, m_LogoDecorationPosition.y + introOffsetY,
        m_LogoDecorationSize.x, m_LogoDecorationSize.y);

    // RGBは白固定。PNG本来の色で描き、登場時と遷移時だけ透明度を変える。
    m_TitleLogoDecoration->GetComponent<UIImageComponent>()->SetColor(
        Color(1.0f, 1.0f, 1.0f, alpha));

    for (std::size_t i = 0; i < m_TitleLetters.size(); ++i)
    {
        const auto& letter = m_TitleLetterLayout[i];

        // 前後の文字で発生タイミングを少しずらす。
        const float phase = m_WorldTime * m_LogoBobSpeed
            - static_cast<float>(i) * m_LogoBobPhaseStep;
        const float bob = m_LogoBobAmplitude * std::sin(phase) * smoothT;

		float pos_x_List[12] = { -2, 40, 70, 99, 128, 160, 198, 231, 264, 297, 330, 363 };
		float pos_y_List[12] = { -13, 0, 0, 0, -5, -12, 0, 0, 0, 0, 0, 0 };
        float font_size_List[12] = {50,36,36,36,42,48,36,36,36,36,36,36};
        setRect(m_TitleLetters[i],
            m_LogoTitlePosition.x + pos_x_List[i],
            m_LogoTitlePosition.y + pos_y_List[i] + introOffsetY + bob,
            letter.Size + 24.0f, letter.Size + 24.0f);

        auto* font = m_TitleLetters[i]->GetComponent<UIFontComponent>();
        font->SetFontSize(layout.Font(font_size_List[i]));
        font->SetColor(Color(1.0f, 0.90f, 0.65f, alpha));
    }

    setRect(m_TitleSubtitle,
        m_LogoSubtitlePosition.x, m_LogoSubtitlePosition.y + introOffsetY,
        390.0f, 36.0f);

    auto* subtitleFont = m_TitleSubtitle->GetComponent<UIFontComponent>();
    subtitleFont->SetFontSize(layout.Font(m_LogoSubtitleSize));
    subtitleFont->SetColor(Color(0.95f, 0.88f, 0.70f, alpha * 0.95f));
}

void TitleScene::DrawMenu(float opacity)
{
    const auto layout = GetMenuLayout();
    UpdateTitleLogoLayout(opacity);
    constexpr float ButtonWidth = 250.0f;
    constexpr float ButtonHeight = 58.0f;

    struct ButtonVisual
    {
        float X;
        float Y;
        float Width;
        float Height;
        float Scale;
        bool Highlighted;
        bool Enabled;
    };

    const auto visual = [](UIButtonComponent* button, float y) -> ButtonVisual
        {
            const bool pressed = button->IsPressed();
            const bool highlighted = button->IsHovered();
            const float scale = pressed ? 0.97f : (highlighted ? 1.05f : 1.0f);
            const float width = ButtonWidth * scale;
            const float height = ButtonHeight * scale;

            return {
                110.0f + (highlighted ? 5.0f : 0.0f),
                y + (ButtonHeight - height) * 0.5f,
                width,
                height,
                scale,
                highlighted, button->IsEnabled()
            };
        };

    const auto start = visual(GetButton(m_StartButton), 330.0f);
    const auto resume = visual(GetButton(m_ContinueButton), 410.0f);
    const auto exit = visual(GetButton(m_ExitButton), 490.0f);

    SpriteRenderer::Begin();

    if (m_LeftGradient)
    {
        SpriteRenderer::Draw(
            m_LeftGradient.Get(), layout.Point(0.0f, 0.0f),
            layout.Point(510.0f, 720.0f), Color(1.0f, 1.0f, 1.0f, opacity));
    }

    // 装飾PNGを文字とメニューラベルより先に描く。
    m_TitleLogoDecoration->Draw();

    if (m_SolidTexture)
    {
        const auto rect = [this, &layout](
            float x, float y, float width, float height, const Color& color)
            {
                SpriteRenderer::Draw(
                    m_SolidTexture.Get(), layout.Point(x, y),
                    layout.Point(width, height), color);
            };

        rect(100.0f, 190.0f, 310.0f, 1.5f,
            Color(0.90f, 0.70f, 0.40f, opacity * 0.8f));

        for (const auto& item : { start, resume, exit })
        {
            const float alpha = opacity * (item.Enabled ? (item.Highlighted ? 1.0f : 0.84f) : 0.42f);
            const Color edge = item.Highlighted
                ? Color(1.0f, 0.82f, 0.46f, alpha)
                : Color(0.71f, 0.54f, 0.31f, alpha);

            rect(item.X, item.Y, item.Width, item.Height,
                Color(0.08f, 0.06f, 0.04f, alpha * 0.76f));

            // 透明な内側を保つため、枠は細い矩形4本で描く。
            rect(item.X, item.Y, item.Width, 2.0f, edge);
            rect(item.X, item.Y + item.Height - 2.0f, item.Width, 2.0f, edge);
            rect(item.X, item.Y, 2.0f, item.Height, edge);
            rect(item.X + item.Width - 2.0f, item.Y, 2.0f, item.Height, edge);

            // 四隅に短い二重線を加え、選択時は装飾も金色に光らせる。
            for (const float x : {item.X + 5.0f, item.X + item.Width - 21.0f})
            {
                rect(x, item.Y + 5.0f, 16.0f, 1.3f, edge);
                rect(x, item.Y + item.Height - 6.3f, 16.0f, 1.3f, edge);
            }
        }
    }

    SpriteRenderer::End();

    FontRenderer::Begin();

    // 先に全字の影を描き、文字間隔を詰めても影が表の文字に被らないようにする。
    for (auto* letter : m_TitleLetters)
    {
        const auto* rect = letter->GetComponent<UIRectComponent>();
        const auto* font = letter->GetComponent<UIFontComponent>();
        const auto shadowPosition = rect->GetPosition() + layout.Point(2.0f, 2.0f);

        FontRenderer::DrawText(
            font->GetText(), font->GetFontSize(),
            shadowPosition, rect->GetSize(),
            Color(0.12f, 0.08f, 0.04f, font->GetColor().w * 0.85f));
    }

    // 本文は1文字ずつUIFontComponentを通して描く。
    for (auto* letter : m_TitleLetters)
    {
        letter->Draw();
    }

    m_TitleSubtitle->Draw();

    const auto drawLabel = [&layout, opacity](
        const ButtonVisual& item, const wchar_t* text)
        {
            const float textAlpha = opacity * (item.Enabled ? (item.Highlighted ? 1.0f : 0.84f) : 0.42f);

            FontRenderer::DrawText(
                text, layout.Font(30.0f * item.Scale),
                layout.Point(item.X + 36.0f, item.Y + 9.0f),
                layout.Point(item.Width - 42.0f, item.Height - 9.0f),
                Color(1.0f, 0.93f, 0.77f, textAlpha));

            if (item.Highlighted)
            {
                FontRenderer::DrawText(
                    L">", layout.Font(27.0f),
                    layout.Point(item.X - 29.0f, item.Y + 10.0f),
                    layout.Point(27.0f, item.Height),
                    Color(1.0f, 0.81f, 0.40f, opacity));
            }
        };

    drawLabel(start, L"START");
    drawLabel(resume, L"CONTINUE");
    drawLabel(exit, L"EXIT");
    FontRenderer::End();
}

void TitleScene::Draw(uint64_t delta)
{
    (void)delta;

    // 深度を使わずに夕空を描き、その手前へTerrain・草・モデルを描く。
    if (m_SkyGradient)
    {
        SpriteRenderer::Begin();
        SpriteRenderer::Draw(
            m_SkyGradient.Get(),
            Vector2(0.0f, 0.0f),
            Vector2(
                static_cast<float>(Window::GetWidth()),
                static_cast<float>(Window::GetHeight()) * 0.62f),
            Color(1.0f, 1.0f, 1.0f, 1.0f));
        SpriteRenderer::End();
    }

    // 夕空と3D地形の間に、山並みと城影を重ねる。
    {
        const float width = static_cast<float>(Window::GetWidth());
        const float height = static_cast<float>(Window::GetHeight());

        // 1280px幅での「1行進んだときの移動量」。奥ほどゆっくり流す。
        constexpr std::array<float, 3> pixelsPerRow{ 1.3f, 3.5f, 7.0f };

        const float scaleX = width / 1280.0f;
        const float walkedRows = (std::max)(0.0f, m_LeadRow - FirstRow);

        SpriteRenderer::Begin();

        for (std::size_t i = 0; i < m_DistantSceneryLayers.size(); ++i)
        {
            if (!m_DistantSceneryLayers[i])
            {
                continue;
            }

            const float shiftX = walkedRows * pixelsPerRow[i] * scaleX;

            // スクロール用の余白を左右に確保し、画像端が画面に出るのを防ぐ。
            const float maxShift = (FinalRow - FirstRow) * pixelsPerRow[i] * scaleX;
            const float margin = maxShift + 16.0f * scaleX;

            SpriteRenderer::Draw(
                m_DistantSceneryLayers[i].Get(),
                Vector2(-margin + shiftX, 0.0f),
                Vector2(width + margin * 2.0f, height * 0.62f),
                Color(1.0f, 1.0f, 1.0f, 1.0f));
        }

        SpriteRenderer::End();
    }

    if (m_Camera)
    {
        // 投影は既存CameraComponent、ビューはタイトル専用の横追従を使う。
        Renderer::SetCamera(m_TitleView, m_Camera->GetProjectionMatrix());

        Renderer::BeginShadowPass(m_TitleShadowFocus);
        m_Objects.DrawShadow();
        Renderer::EndShadowPass();

        m_Objects.DrawWorld();
    }

    // ループの暗転はWorldの上・UIの下。メニュー操作は続けられる。
    if (m_WorldFade > 0.0f && m_SolidTexture)
    {
        SpriteRenderer::Begin();
        SpriteRenderer::Draw(m_SolidTexture.Get(), Vector2(0.0f, 0.0f),
            Vector2(static_cast<float>(Window::GetWidth()),
                static_cast<float>(Window::GetHeight())),
            Color(0.0f, 0.0f, 0.0f, m_WorldFade));
        SpriteRenderer::End();
    }

    const float progress = m_TransitionTime / FadeDuration;
    const float uiOpacity = 1.0f - (std::min)(progress / 0.65f, 1.0f);
    DrawMenu(uiOpacity);
    if (m_SaveSlotMode != SaveSlotMode::Closed)
        DrawSaveSlots();

    // SpriteとFontの後に描き、文字を含む画面全体を覆う。
    if (m_State != TitleSceneState::Idle && m_SolidTexture)
    {
        const float fadeAlpha = progress * progress * (3.0f - 2.0f * progress);

        SpriteRenderer::Begin();
        SpriteRenderer::Draw(
            m_SolidTexture.Get(), Vector2(0.0f, 0.0f),
            Vector2(
                static_cast<float>(Window::GetWidth()),
                static_cast<float>(Window::GetHeight())),
            Color(0.0f, 0.0f, 0.0f, fadeAlpha));
        SpriteRenderer::End();
    }

    //DebugUI::RegisterDebugFunction(
    //    [this]()
    //    {
    //        m_Objects.
    //            DrawDebugUI();
    //    });
}



