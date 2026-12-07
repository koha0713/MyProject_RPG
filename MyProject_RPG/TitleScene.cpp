#include "TitleScene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include <Windows.h>

#include "AnimatorComponent.h"
#include "AudioSourceComponent.h"
#include "CameraComponent.h"
#include "CharacterAnimationComponent.h"
#include "CharacterStatusComponent.h"
#include "EnemyAIComponent.h"
#include "FontRenderer.h"
#include "GrassRendererComponent.h"
#include "GridPositionComponent.h"
#include "ModelComponent.h"
#include "Renderer.h"
#include "ResourceManager.h"
#include "SceneManager.h"
#include "SpriteRenderer.h"
#include "TerrainRendererComponent.h"
#include "TransformComponent.h"
#include "UIButtonComponent.h"
#include "UIRectComponent.h"
#include "Window.h"

namespace
{
    constexpr int MapWidth = 16;
    constexpr int MapHeight = 15;
    constexpr float CellSize = 2.0f;
    constexpr float FadeDuration = 0.8f;
    constexpr float Pi = 3.14159265359f;

    constexpr wchar_t TitleText[] = L"グリッド・アドベンチャー";
    constexpr wchar_t SubtitleText[] = L"― まだ見ぬ世界を、歩いていく ―";

    // 配置は1280×720基準。入力座標と描画座標に同じ倍率を使う。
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
    m_EnemyWait = 0.0f;
    m_EnemyHasActed = false;

    if (!CreateUITextures())
    {
        OutputDebugStringA("[TitleScene] UI texture creation failed.\n");
    }

    CreateWorld();
    m_StartButton = CreateButton("TitleStart");
    m_ExitButton = CreateButton("TitleExit");
    LayoutButtons();
    CreateAudio();

    // モデル、Grid座標、再生クリップを設定してから初期化する。
    m_Objects.Initialize();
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
    m_VisibleTexture.Finalize();
    m_VisibleMap.Clear();
    m_TerrainData.Clear();
    m_Grid.Finalize();

    m_SolidTexture.Reset();
    m_LeftGradient.Reset();
    m_SkyGradient.Reset();

    m_Camera = nullptr;
    m_Terrain = nullptr;
    m_EnemyAI = nullptr;
    m_NpcTransform = nullptr;
    m_NpcAnimation = nullptr;
    m_StartButton = nullptr;
    m_ExitButton = nullptr;
    m_HoveredButton = nullptr;
    m_Bgm = nullptr;
    m_MenuSound = nullptr;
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
    sun.Direction = Vector3(-0.65f, -0.46f, 0.45f);
    sun.LightColor = Color(1.0f, 0.84f, 0.64f, 1.0f);
    sun.Intensity = 0.9f;
    Renderer::SetDirectionalLight(sun);
    Renderer::SetAmbientLight(Color(0.23f, 0.24f, 0.29f, 1.0f));

    if (!m_Grid.Initialize(MapWidth, MapHeight, CellSize))
    {
        return;
    }

    // 小規模なGrass/Dirtマップを組み、中央右へ続く土の道を作る。
    for (int y = 0; y < MapHeight; ++y)
    {
        // 手前から中景までは直線。NPCの歩行区間を過ぎてから右へ曲げる。
        const int roadX = 8 + (y >= 9 ? 1 : 0) + (y >= 12 ? 1 : 0);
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

    // NPCの歩行ルートより奥、道の右手に建物を置く。
    constexpr GridPosition houseCell{ 6, 10 };

    auto* house = CreateModel(
        "TitleHouse",
        "Assets/Models/field/House_1.fbx",
        nullptr,
        m_Grid.GridToWorld(houseCell),
        1.0f);

    if (house)
    {
        auto* transform = house->GetComponent<TransformComponent>();
        transform->SetRotation(-1.6f, 0.0f, 0.0f);
        m_Grid.SetCellType(houseCell, GridCellType::Blocked);
    }

    auto* forest = CreateModel(
        "TitleForest", "Assets/Models/Nature/NormalTree_1.fbx",
        "Assets/Models/Nature/BirchTree_Bark.png",
        m_Grid.GridToWorld({ 5, 11 }), 1.0f);

    forest->GetComponent<ModelComponent>()->SetTexture(
		1, "Assets/Models/Nature/Grass.png");

	forest->GetComponent<TransformComponent>()->SetRotation(-1.6f, 0.0f, 0.0f);

    // 右手前の草地に岩を置く。描画位置と当たり判定は同じマスを使う。
    constexpr GridPosition rockCell{ 5, 5 };

    if (auto* rock = CreateModel(
        "TitleRock",
        "Assets/Models/Nature/Rock_1.fbx",
        "Assets/Models/Nature/Rocks.png",
        m_Grid.GridToWorld(rockCell),
        2.0f))
    {
        rock->GetComponent<TransformComponent>()->SetRotation(-1.6f, 0.0f, 0.0f);
        m_Grid.SetCellType(rockCell, GridCellType::Blocked);
    }

    // 既存のWarriorモデルを、道を歩く仮NPCとして使う。
    auto* npc = CreateModel(
        "TitleTraveler", "Assets/Models/Character/Player/Warrior.fbx",
        "Assets/Models/Character/Player/Warrior_Texture.png",
        Vector3(18.0f, 0.0f, 12.0f), 0.01f);

    if (npc)
    {
        auto* model = npc->GetComponent<ModelComponent>();
        model->SetTexture(
            1, "Assets/Models/Character/Player/Warrior_Sword_Texture.png");

        m_NpcTransform = npc->GetComponent<TransformComponent>();
        m_NpcAnimation = npc->AddComponent<CharacterAnimationComponent>();
        m_NpcAnimation->SetIdleAnimation(AnimationID::Idle);
        m_NpcAnimation->SetMoveAnimation(AnimationID::Walk);
    }

    // 敵は本編と同じGrid移動・巡回AIで動く。
    constexpr GridPosition enemySpawn{ 6, 7 };
    auto* enemy = CreateModel(
        "TitleMonster", "Assets/Models/Enemy/Big_FBX/Bunny.fbx",
        "Assets/Models/Enemy/Atlas_Monsters.png",
        m_Grid.GridToWorld(enemySpawn), 0.01f);

    if (enemy)
    {
        enemy->SetTag(Tag::Enemy);

        auto* grid = enemy->AddComponent<GridPositionComponent>();
        grid->SetGridMap(&m_Grid);

        if (!grid->SetGridPosition(enemySpawn))
        {
            enemy->Destroy();
            return;
        }

        auto* status = enemy->AddComponent<CharacterStatusComponent>();
        status->SetMaxHP(5);
        status->SetAgility(1);

        auto* animation = enemy->AddComponent<CharacterAnimationComponent>();
        animation->SetIdleAnimation(AnimationID::Idle);
        animation->SetMoveAnimation(AnimationID::Walk);

        m_EnemyAI = enemy->AddComponent<EnemyAIComponent>();
        EnemyAIParameter parameter{};
        parameter.TerritoryRange = 2;
        m_EnemyAI->SetParameter(parameter);
    }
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

    // 注視点を固定し、24秒周期で左右にゆっくり振る。
    const Vector3 target(15.0f, 1.3f, 15.0f);
    constexpr float distance = 16.0f;
    // Xは上下。0で水平、正の値で見下ろす。
    constexpr float pitch = 0.27f;

    // Yは左右。基準角を中心に24秒周期でゆっくり揺らす。
    const float yaw = 0.14f
        + 0.17f * std::sin(m_WorldTime * (2.0f * Pi / 24.0f));

    // カメラ位置を求める行列にも、Transformにも同じ回転を使用する。
    const Matrix4x4 rotation =
        Matrix4x4::CreateFromYawPitchRoll(yaw, pitch, 0.0f);

    // CameraComponent::GetViewMatrix()と同じ+Z基準で前方を求める。
    const Vector3 forward = Vector3::TransformNormal(
        Vector3(0.0f, 0.0f, 1.0f), rotation);
    const Vector3 eye = target - forward * distance;

    // 正のpitchで下を向くため、eyeは注視点より上に来る。
    transform->SetPosition(eye);
    transform->SetRotation(-pitch, yaw + 3.1f, 0.0f);

    if (m_Terrain)
    {
        m_Terrain->SetCameraPosition(eye);
    }
}

void TitleScene::UpdateWorld(float seconds)
{
    // NPCは道の短い区間を往復し、両端で一度立ち止まる。
    if (m_NpcTransform && m_NpcAnimation)
    {
        const float phase = std::fmod(m_WorldTime, 10.0f);
        const bool outbound = phase >= 1.0f && phase < 5.0f;
        const bool inbound = phase >= 6.0f;

        float distance = 0.0f;
        if (outbound)
        {
            distance = phase - 1.0f;
            m_NpcTransform->SetRotation(0.0f, 0.0f, 0.0f);
        }
        else if (inbound)
        {
            distance = 10.0f - phase;
            m_NpcTransform->SetRotation(0.0f, Pi, 0.0f);
        }
        else if (phase >= 5.0f)
        {
            distance = 4.0f;
        }

        m_NpcTransform->SetPosition(Vector3(18.0f, 0.0f, 12.0f + distance));
        m_NpcAnimation->ChangeState(outbound || inbound
            ? CharacterAnimationState::Move
            : CharacterAnimationState::Idle);
    }

    // タイトル側の時計で敵の行動を開始し、行動中はリセットしない。
    if (m_EnemyAI && (!m_EnemyHasActed || m_EnemyAI->IsActionFinished()))
    {
        m_EnemyWait += seconds;
        if (m_EnemyWait >= 0.7f)
        {
            m_EnemyWait = 0.0f;
            m_EnemyAI->ResetAction();
            m_EnemyAI->Act();
            m_EnemyHasActed = true;
        }
    }
}

GameObject* TitleScene::CreateButton(const char* name)
{
    auto* object = m_Objects.Create<GameObject>();
    object->SetName(name);
    object->SetTag(Tag::UI);
    object->AddComponent<UIRectComponent>();
    object->AddComponent<UIButtonComponent>();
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
    place(m_ExitButton, 410.0f);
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

    // 上は落ち着いた青紫。地平線に近づくほど夕焼け色にする。
    std::array<std::uint32_t, 64> sky{};
    for (std::size_t i = 0; i < sky.size(); ++i)
    {
        const float t = static_cast<float>(i)
            / static_cast<float>(sky.size() - 1);

        const auto r = static_cast<std::uint32_t>(42.0f + 180.0f * t);
        const auto g = static_cast<std::uint32_t>(53.0f + 98.0f * t);
        const auto b = static_cast<std::uint32_t>(94.0f + 24.0f * t);

        // DXGI_FORMAT_R8G8B8A8_UNORMのバイト順で格納する。
        sky[i] = r | (g << 8) | (b << 16) | 0xFF000000u;
    }

    const bool skyCreated = CreateStripTexture(
        sky.data(), 1, m_SkyGradient, static_cast<UINT>(sky.size()));

    return leftGradientCreated && skyCreated;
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

    auto* seObject = m_Objects.Create<GameObject>();
    seObject->SetName("TitleMenuSE");
    m_MenuSound = seObject->AddComponent<AudioSourceComponent>();
    m_MenuSound->SetSoundPath(L"Assets/Sound/決定ボタンを押す2.wav");
    m_MenuSound->Set3D(false);
    m_MenuSound->SetLoop(false);
    m_MenuSound->SetCategory(SoundCategory::SE);
}

void TitleScene::BeginTransition(TitleSceneState state)
{
    m_State = state;
    m_TransitionTime = 0.0f;
    m_HoveredButton = nullptr;

    GetButton(m_StartButton)->SetEnabled(false);
    GetButton(m_ExitButton)->SetEnabled(false);

    if (m_MenuSound)
    {
        m_MenuSound->PlayOneShot(0.8f);
    }
}

void TitleScene::Update(uint64_t delta)
{
    // 暗転したフレームをDrawで一度表示してから遷移する。
    if (m_State != TitleSceneState::Idle && m_TransitionTime >= FadeDuration)
    {
        if (m_State == TitleSceneState::Starting)
        {
            SceneManager::SetCurrentScene("TownScene");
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
    UpdateCamera();
    UpdateWorld(seconds);

    if (m_State != TitleSceneState::Idle)
    {
        m_TransitionTime = (std::min)(m_TransitionTime + seconds, FadeDuration);
        if (m_Bgm)
        {
            m_Bgm->SetVolume(1.0f - m_TransitionTime / FadeDuration);
        }
        return;
    }

    if (GetButton(m_StartButton)->IsClicked())
    {
        BeginTransition(TitleSceneState::Starting);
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
    else if (GetButton(m_ExitButton)->IsHovered())
    {
        hovered = m_ExitButton;
    }

    // ボタンに入った瞬間だけ、小音量で鳴らす。
    if (hovered != m_HoveredButton)
    {
        m_HoveredButton = hovered;
        if (hovered && m_MenuSound)
        {
            m_MenuSound->PlayOneShot(0.16f);
        }
    }
}

void TitleScene::DrawMenu(float opacity)
{
    const auto layout = GetMenuLayout();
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
                highlighted
            };
        };

    const auto start = visual(GetButton(m_StartButton), 330.0f);
    const auto exit = visual(GetButton(m_ExitButton), 410.0f);

    SpriteRenderer::Begin();

    if (m_LeftGradient)
    {
        SpriteRenderer::Draw(
            m_LeftGradient.Get(), layout.Point(0.0f, 0.0f),
            layout.Point(700.0f, 720.0f), Color(1.0f, 1.0f, 1.0f, opacity));
    }

    if (m_SolidTexture)
    {
        const auto rect = [this, &layout](
            float x, float y, float width, float height, const Color& color)
            {
                SpriteRenderer::Draw(
                    m_SolidTexture.Get(), layout.Point(x, y),
                    layout.Point(width, height), color);
            };

        rect(100.0f, 190.0f, 390.0f, 1.5f,
            Color(0.90f, 0.70f, 0.40f, opacity * 0.8f));

        for (const auto& item : { start, exit })
        {
            const float alpha = opacity * (item.Highlighted ? 1.0f : 0.84f);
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
        }
    }

    SpriteRenderer::End();

    FontRenderer::Begin();

    FontRenderer::DrawText(
        TitleText, layout.Font(46.0f),
        layout.Point(98.0f, 115.0f), layout.Point(630.0f, 74.0f),
        Color(1.0f, 0.90f, 0.69f, opacity));

    FontRenderer::DrawText(
        SubtitleText, layout.Font(21.0f),
        layout.Point(100.0f, 208.0f), layout.Point(540.0f, 40.0f),
        Color(1.0f, 0.91f, 0.75f, opacity));

    const auto drawLabel = [&layout, opacity](
        const ButtonVisual& item, const wchar_t* text)
        {
            const float textAlpha = opacity * (item.Highlighted ? 1.0f : 0.84f);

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

    if (m_Camera)
    {
        Renderer::SetCamera(
            m_Camera->GetViewMatrix(),
            m_Camera->GetProjectionMatrix());

        Renderer::BeginShadowPass(Vector3(17.0f, 0.0f, 15.0f));
        m_Objects.DrawShadow();
        Renderer::EndShadowPass();

        m_Objects.DrawWorld();
    }

    const float progress = m_TransitionTime / FadeDuration;
    const float uiOpacity = 1.0f - (std::min)(progress / 0.65f, 1.0f);
    DrawMenu(uiOpacity);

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