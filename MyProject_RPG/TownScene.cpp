#include "TownScene.h"

#include "TownSceneUI.h"
#include "GuildQuestUI.h"

#include "QuestManager.h"
#include "SaveManager.h"
#include "InputManager.h"
#include <limits>
#include "SceneManager.h"

#include "SpriteRenderer.h"
#include "FontRenderer.h"

#include "AudioSourceComponent.h"

#include "DebugUI.h"

#include <memory>

#include <algorithm>
#include <array>
#include <d3d11.h>
#include <wrl/client.h>

#include "AnimatorComponent.h"
#include "CameraComponent.h"
#include "GrassRendererComponent.h"
#include "GridMap.h"
#include "ModelComponent.h"
#include "Renderer.h"
#include "ResourceManager.h"
#include "TerrainMapData.h"
#include "TerrainRendererComponent.h"
#include "Texture.h"
#include "TransformComponent.h"
#include "VisibilityTexture.h"
#include "Window.h"

namespace
{
	constexpr float TownPanSeconds = 0.42f;
	constexpr float TownFadeSeconds = 0.16f;
	constexpr float DepartureFadeSeconds = 0.42f;
	constexpr int TownWidth = 24;
	constexpr int TownDepth = 28;
	constexpr float TownCellSize = 2.0f;

	struct TownCameraPreset
	{
		Vector3 Position;
		Vector3 Target;
	};

	struct TownShortcut
	{
		const wchar_t* Label;
		TownSceneState State;
		GridPosition Cell;
		bool IsGate;
	};

	// 広場から見て、奥の街道に城門、左右に施設を置く。
	const TownShortcut TownShortcuts[] = {
		{ L"冒険者ギルド", TownSceneState::GuildInterior, { 15, 12 }, false },
		{ L"ショップ", TownSceneState::Shop, { 9, 12 }, false },
		{ L"酒場", TownSceneState::Tavern, { 8, 7 }, false },
		{ L"宿屋", TownSceneState::Inn, { 16, 8 }, false },
		{ L"市場", TownSceneState::Market, { 18, 14 }, false },
		{ L"王城", TownSceneState::Castle, { 7, 17 }, false },
		{ L"城門・出発", TownSceneState::Overview, { 12, 18 }, true },
	};

	constexpr std::size_t TownShortcutCount = sizeof(TownShortcuts) / sizeof(TownShortcuts[0]);

	float TownEase(float t)
	{
		t = (std::max)(0.0f, (std::min)(t, 1.0f));
		return t * t * (3.0f - 2.0f * t);
	}

	struct TownShortcutRect
	{
		Vector2 Position;
		Vector2 Size;
	};

	TownShortcutRect ShortcutRect(std::size_t index)
	{
		const float sx = static_cast<float>(Window::GetWidth()) / 1280.0f;
		const float sy = static_cast<float>(Window::GetHeight()) / 720.0f;
		return {
			Vector2((78.0f + 162.0f * static_cast<float>(index)) * sx, 650.0f * sy),
			Vector2(152.0f * sx, 43.0f * sy)
		};
	}
}

struct TownScene::TownDiorama
{
	enum class Phase {
		Ready, Focus, FadeToInterior, RevealInterior,
		FadeToTown, Return, Departing
	};

	// Objectsは参照先のTerrain/Visibilityより先に破棄される。
	TerrainMapData TerrainData;
	VisibilityMap VisibleMap;
	VisibilityTexture VisibleTexture;
	GridMap Grid;
	GameObjectManager Objects;
	CameraComponent* Camera = nullptr;
	TerrainRendererComponent* Terrain = nullptr;
	AudioSourceComponent* SelectSound = nullptr;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> Solid;
	TownCameraPreset Overview{};
	std::array<TownCameraPreset, TownShortcutCount> FacilityPresets{};
	TownCameraPreset Current{};
	TownCameraPreset From{};
	TownCameraPreset To{};
	Phase Motion = Phase::Ready;
	TownSceneState Destination = TownSceneState::Overview;
	bool Gate = false;
	bool Interior = false;
	bool ShopFromGuild = false;
	int Hovered = -1;
	float Elapsed = 0.0f;
	float Fade = 0.0f;

	void Begin(Phase phase)
	{
		Motion = phase;
		Elapsed = 0.0f;
	}

	GameObject* AddModel(const char* name, const char* path, const Vector3& position,
		float scale, float pitch, float yaw, const char* texture = nullptr,
		const char* secondTexture = nullptr)
	{
		auto* object = Objects.Create<GameObject>();
		object->SetName(name);
		object->SetTag(Tag::Stage);
		auto* transform = object->AddComponent<TransformComponent>();
		transform->SetPosition(position);
		transform->SetScale(scale);
		transform->SetRotation(pitch, yaw, 0.0f);
		auto* model = object->AddComponent<ModelComponent>();
		if (!model->SetModel(path))
		{
			object->Destroy();
			return nullptr;
		}
		if (texture)
			model->SetTexture(0, texture);
		if (secondTexture)
			model->SetTexture(1, secondTexture);
		return object;
	}

	void Initialize()
	{
		auto* cameraObject = Objects.Create<GameObject>();
		cameraObject->SetName("TownCamera");
		cameraObject->AddComponent<TransformComponent>();
		Camera = cameraObject->AddComponent<CameraComponent>();
		Camera->SetFieldOfView(49.0f);
		Camera->SetFarClip(110.0f);

		auto* soundObject = Objects.Create<GameObject>();
		soundObject->SetName("TownFacilitySE");
		SelectSound = soundObject->AddComponent<AudioSourceComponent>();
		SelectSound->SetSoundPath(L"Assets/Sound/決定ボタンを押す2.wav");
		SelectSound->Set3D(false);
		SelectSound->SetCategory(SoundCategory::SE);

		// 既存SpriteRendererでボタンと暗転を描くための白ピクセル。
		const std::uint32_t white = 0xffffffffu;
		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = desc.Height = desc.MipLevels = desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		D3D11_SUBRESOURCE_DATA data{};
		data.pSysMem = &white;
		data.SysMemPitch = sizeof(white);
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		auto* device = Renderer::GetDevice();
		if (SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())))
			device->CreateShaderResourceView(texture.Get(), nullptr, Solid.GetAddressOf());

		if (!Grid.Initialize(TownWidth, TownDepth, TownCellSize))
		{
			Objects.Initialize();
			return;
		}

		const Vector3 plaza = Grid.GridToWorld({ 12, 10 });
		Overview = { plaza + Vector3(0.0f, 21.0f, -22.0f),
			plaza + Vector3(0.0f, 0.5f, 2.0f) };
		Current = Overview;
		for (std::size_t i = 0; i < TownShortcutCount; ++i)
		{
			const auto& shortcut = TownShortcuts[i];
			const Vector3 anchor = Grid.GridToWorld(shortcut.Cell);
			FacilityPresets[i] = { anchor + Vector3(1.0f, 5.8f, -10.5f),
				anchor + Vector3(0.0f, shortcut.IsGate ? 1.4f : 2.2f, 0.0f) };
		}

		for (int z = 0; z < TownDepth; ++z)
		{
			for (int x = 0; x < TownWidth; ++x)
			{
				TerrainCellData cell{};
				cell.Position = { x, z };
				const bool road = x == 11 || x == 12;
				const bool square = x >= 9 && x <= 15 && z >= 8 && z <= 11;
				cell.Type = road || square ? TerrainType::Dirt : TerrainType::Grass;
				cell.VisualSeed = static_cast<std::uint32_t>(z * TownWidth + x + 1);
				TerrainData.Cells.push_back(cell);
			}
		}

		auto* terrainObject = Objects.Create<GameObject>();
		terrainObject->SetName("TownTerrain");
		Terrain = terrainObject->AddComponent<TerrainRendererComponent>();
		Terrain->SetTerrainData(&TerrainData);
		Terrain->SetCellSize(TownCellSize);
		const auto grass = RESOURCE_MANAGER.LoadTexture("Assets/Textures/Terrain/Grass01.png");
		const auto dirt = RESOURCE_MANAGER.LoadTexture("Assets/Textures/Terrain/Sand01.png");
		const auto rock = RESOURCE_MANAGER.LoadTexture("Assets/Textures/Terrain/Rock01.png");
		Terrain->SetTerrainTextures(grass, dirt, rock, dirt);
		if (Terrain->BuildTerrain() &&
			VisibleMap.Initialize(TerrainData) &&
			VisibleTexture.Initialize(device, TownWidth, TownDepth))
		{
			// 町では全セルを一度だけ可視にして、既存の草の風揺れを使う。
			for (const auto& cell : TerrainData.Cells)
				VisibleMap.SetVisible(cell.Position);
			if (VisibleTexture.Update(Renderer::GetDeviceContext(), VisibleMap))
			{
				auto* grassObject = Objects.Create<GameObject>();
				grassObject->SetName("TownGrass");
				auto* renderer = grassObject->AddComponent<GrassRendererComponent>();
				renderer->SetCellSize(TownCellSize);
				renderer->SetTerrainData(&TerrainData);
				renderer->SetVisibilityMap(&VisibleMap);
				renderer->SetVisibilityTexture(&VisibleTexture);
				renderer->SetGrassTexture(
					RESOURCE_MANAGER.LoadTexture("Assets/Textures/Terrain/GrassBlade.png"));
				renderer->BuildGrass(Terrain->GetChunks());
			}
		}

		// 施設用FBXの差し替えはこの表。Cellはショートカットと共通。
		struct Building
		{
			const char* Name;
			const char* Model;
			float Scale;
			float Yaw;
		};
		const Building buildings[] = {
			{ "TownGuild", "Assets/Models/field/House_2.fbx", 2.1f, -0.30f },
			{ "TownShop", "Assets/Models/field/House_1.fbx", 1.65f, 0.40f },
			{ "TownTavern", "Assets/Models/field/House_2.fbx", 1.75f, -0.35f },
			{ "TownInn", "Assets/Models/field/House_1.fbx", 1.65f, 0.30f },
			{ "TownMarket", "Assets/Models/field/House_1.fbx", 1.35f, 0.45f },
			{ "TownCastle", "Assets/Models/field/House_2.fbx", 2.40f, 0.10f },
		};
		for (std::size_t i = 0; i < sizeof(buildings) / sizeof(buildings[0]); ++i)
		{
			const auto& building = buildings[i];
			AddModel(building.Name, building.Model, Grid.GridToWorld(TownShortcuts[i].Cell),
				building.Scale, -1.6f, building.Yaw);
		}

		// 城門の仮モデルは街道を塞がないように両脇へ置く。
		const int gateRow = TownShortcuts[6].Cell.Y;
		AddModel("TownGateWest", "Assets/Models/field/House_1.fbx",
			Grid.GridToWorld({ 10, gateRow }), 1.5f, -1.6f, 0.0f);
		AddModel("TownGateEast", "Assets/Models/field/House_1.fbx",
			Grid.GridToWorld({ 14, gateRow }), 1.5f, -1.6f, 0.0f);

		const GridPosition trees[] = {
			{ 5, 8 }, { 6, 11 }, { 8, 14 }, { 17, 8 }, { 17, 11 },
			{ 19, 12 }, { 9, 19 }, { 15, 19 }, { 17, 21 }, { 7, 22 }
		};
		for (const auto& cell : trees)
		{
			AddModel("TownTree", "Assets/Models/Nature/NormalTree_1.fbx",
				Grid.GridToWorld(cell), 1.2f, -1.6f, 0.0f,
				"Assets/Models/Nature/BirchTree_Bark.png", "Assets/Models/Nature/Grass.png");
		}
		AddModel("TownPlazaRock", "Assets/Models/Nature/Rock_1.fbx",
			Grid.GridToWorld({ 8, 10 }), 1.35f, -1.6f, 0.0f,
			"Assets/Models/Nature/Rocks.png");

		// 現在のFieldと同じWarrior/Ranger/Wizardのモデルを表示する。
		auto* warrior = AddModel("TownWarrior", "Assets/Models/Character/Player/Warrior.fbx",
			plaza + Vector3(-1.5f, 0.0f, 0.0f), 0.01f, 0.0f, 2.6f,
			"Assets/Models/Character/Player/Warrior_Texture.png",
			"Assets/Models/Character/Player/Warrior_Sword_Texture.png");
		auto* ranger = AddModel("TownRanger", "Assets/Models/Character/Player/Ranger.fbx",
			plaza + Vector3(0.0f, 0.0f, -1.0f), 0.01f, 0.0f, 3.3f,
			"Assets/Models/Character/Player/Ranger_Texture.png",
			"Assets/Models/Character/Player/Ranger_Bow_Texture.png");
		auto* wizard = AddModel("TownWizard", "Assets/Models/Character/Player/Wizard.fbx",
			plaza + Vector3(1.5f, 0.0f, 0.4f), 0.01f, 0.0f, 3.9f,
			"Assets/Models/Character/Player/Wizard_Texture.png");

		Objects.Initialize();
		PlayIdle(warrior, AnimationID::IdleWeapon);
		PlayIdle(ranger, AnimationID::Idle);
		PlayIdle(wizard, AnimationID::IdleAttacking);
	}

	static void PlayIdle(GameObject* object, AnimationID preferred)
	{
		auto* animator = object ? object->GetComponent<AnimatorComponent>() : nullptr;
		if (!animator)
			return;
		if (animator->HasAnimation(preferred))
			animator->PlayAnimation(preferred, true, 0.10f);
		else if (animator->HasAnimation(AnimationID::Idle))
			animator->PlayAnimation(AnimationID::Idle, true, 0.10f);
	}

	void DrawWorld()
	{
		if (!Camera || !Terrain)
			return;

		DirectionalLight sun;
		sun.Direction = Vector3(-0.65f, -0.62f, 0.38f);
		sun.LightColor = Color(1.0f, 0.84f, 0.63f, 1.0f);
		sun.Intensity = 1.0f;
		Renderer::SetDirectionalLight(sun);
		Renderer::SetAmbientLight(Color(0.39f, 0.35f, 0.32f, 1.0f));

		// TitleSceneと同じ右手系のViewを使い、上方向をYに固定する。
		Camera->GetOwner()->GetComponent<TransformComponent>()->SetPosition(Current.Position);
		Terrain->SetCameraPosition(Current.Position);
		const Matrix4x4 view(DirectX::XMMatrixLookAtRH(
			Current.Position, Current.Target, Vector3(0.0f, 1.0f, 0.0f)));
		Renderer::SetCamera(view, Camera->GetProjectionMatrix());
		Renderer::BeginShadowPass(Current.Target);
		Objects.DrawShadow();
		Renderer::EndShadowPass();
		Objects.DrawWorld();
	}
};

TownScene::TownScene() = default;

//=====================================================
// Destructor
//=====================================================

TownScene::~TownScene() =
default;

//=====================================================
// Initialize
//=====================================================

void TownScene::Initialize()
{
	m_Diorama = std::make_unique<TownDiorama>();
	m_Diorama->Initialize();
	//=================================================
	// Town UI
	//=================================================

	m_UI =
		std::make_unique<
		TownSceneUI>();

	m_UI->Initialize(
		m_GameObjectManager);

	//=================================================
	// Guild Quest UI
	//=================================================

	m_GuildQuestUI =
		std::make_unique<
		GuildQuestUI>();

	m_GuildQuestUI->Initialize(
		m_GameObjectManager);

	//=================================================
	// GameObject
	//=================================================

	m_GameObjectManager.Initialize();

	//=================================================
	// Initial State
	//=================================================

	m_CurrentState =
		TownSceneState::Overview;

	m_SelectedQuest =
		nullptr;

	m_IsQuestAcceptPending =
		false;

	m_GuildQuestUI->ApplyState(
		m_CurrentState,
		nullptr);

	// BGM
	GameObject* bgmObject =
		m_GameObjectManager.Create<GameObject>();

	bgmObject->SetName(
		"TownBGM");
	bgmObject->SetTag(
		Tag::None);
	auto* audio =
		bgmObject->AddComponent<AudioSourceComponent>();

	if (audio)
	{
		audio->SetSoundPath(
			L"Assets/Sound/BGM/Town_BGM.wav");
		audio->Set3D(
			false);
		audio->SetLoop(
			true);
		audio->SetVolume(
			1.0f);
		audio->SetCategory(
			SoundCategory::BGM);
		audio->Play();
	}
}

//=====================================================
// Finalize
//=====================================================

void TownScene::Finalize()
{
	if (m_Diorama)
	{
		m_Diorama->Objects.Clear();
		m_Diorama->VisibleTexture.Finalize();
		m_Diorama->Grid.Finalize();
		m_Diorama.reset();
	}
	m_SelectedQuest =
		nullptr;

	m_IsQuestAcceptPending =
		false;

	if (m_GuildQuestUI)
	{
		m_GuildQuestUI->
			Finalize();

		m_GuildQuestUI.reset();
	}

	if (m_UI)
	{
		m_UI->Finalize();

		m_UI.reset();
	}

	m_GameObjectManager.Clear();
}

//=====================================================
// Update
//=====================================================

void TownScene::Update(
	uint64_t delta)
{
	auto& town = *m_Diorama;
	if (!town.Interior)
		town.Objects.Update(delta);

	// 遷移中はUIコンポーネントも入力更新せず、複数画面の操作を防ぐ。
	const float seconds = (std::min)(static_cast<float>(delta) / 1'000'000.0f, 0.1f);
	if (town.Motion != TownDiorama::Phase::Ready)
	{
		UpdateTownTransition(seconds);
		return;
	}

	if (town.Interior && !m_IsQuestAcceptPending &&
		(INPUT_MANAGER.IsKeyPressed(KeyCode::Escape) ||
			INPUT_MANAGER.IsMousePressed(MouseButton::Right)))
	{
		ReturnToOverview();
		return;
	}

	// 町の全景でのEscは従来どおり保存してタイトルに戻る。
	if (m_CurrentState == TownSceneState::Overview &&
		INPUT_MANAGER.IsKeyPressed(KeyCode::Escape))
	{
		if (SAVE_MANAGER.Save())
		{
			SceneManager::SetCurrentScene("TitleScene");
			return;
		}
	}

	if (!town.Interior)
	{
		UpdateTownOverview();
		return;
	}

	m_GameObjectManager.Update(
		delta);

	//=================================================
	// UI Visual
	//=================================================

	if (m_UI)
	{
		m_UI->UpdateVisuals(
			m_CurrentState);
	}

	if (m_GuildQuestUI)
	{
		m_GuildQuestUI->Update(
			delta,
			m_CurrentState);
	}

	//=================================================
	// State
	//=================================================

	switch (m_CurrentState)
	{
	case TownSceneState::GuildInterior:

		UpdateGuildInterior();

		break;

	case TownSceneState::Reception:

		UpdateReception();

		break;

	case TownSceneState::Shop:

		UpdateShop();

		break;

	case TownSceneState::QuestBoard:

		UpdateQuestBoard();

		break;

	case TownSceneState::QuestDetail:

		UpdateQuestDetail(
			delta);

		break;

	case TownSceneState::Inn:

		UpdateInn();

		break;

	case TownSceneState::Tavern:

		UpdateTavern();

		break;

	case TownSceneState::Market:

		UpdateMarket();

		break;

	case TownSceneState::Castle:

		UpdateCastle();

		break;

	default:
		break;
	}
}

//=====================================================
// Draw
//=====================================================

void TownScene::Draw(
	uint64_t delta)
{
	(void)delta;

	auto& town = *m_Diorama;
	const bool ready = town.Motion == TownDiorama::Phase::Ready;

	if (town.Interior)
	{
		SpriteRenderer::Begin();
		m_GameObjectManager.Draw();
		SpriteRenderer::End();

		FontRenderer::Begin();
		m_GameObjectManager.DrawFont();
		FontRenderer::End();
	}
	else
	{
		if (town.Solid)
		{
			// 地形の奥に夕方の空色を敷き、地平線の黒抜けを防ぐ。
			SpriteRenderer::Begin();
			SpriteRenderer::Draw(town.Solid.Get(), Vector2(0.0f, 0.0f),
				Vector2(static_cast<float>(Window::GetWidth()), static_cast<float>(Window::GetHeight())),
				Color(0.67f, 0.52f, 0.48f, 1.0f));
			SpriteRenderer::End();
		}
		town.DrawWorld();
		if (ready)
			DrawTownShortcuts();
	}

	if (ready)
	{
		const auto status = L"所持金 " + std::to_wstring(SAVE_MANAGER.Data().Gold) +
			L"  ランク " + std::to_wstring(QUEST_MANAGER.GetRank());
		const Color gold(1.0f, 0.90f, 0.68f, 1.0f);
		FontRenderer::Begin();
		FontRenderer::DrawText(status, 22.0f, Vector2(24.0f, 18.0f),
			Vector2(420.0f, 34.0f), gold);
		if (!town.Interior || SAVE_MANAGER.SaveFailed())
		{
			FontRenderer::DrawText(
				SAVE_MANAGER.SaveFailed() ? L"保存に失敗しました。町でEscを押すと再試行します。" :
				L"Esc  保存してタイトルに戻る",
				18.0f, Vector2(24.0f, 54.0f), Vector2(600.0f, 34.0f), gold);
		}
		FontRenderer::End();
	}

	// フェードは文字より後で描画し、画面全体を覆う。
	if (town.Fade > 0.0f && town.Solid)
	{
		SpriteRenderer::Begin();
		SpriteRenderer::Draw(town.Solid.Get(), Vector2(0.0f, 0.0f),
			Vector2(static_cast<float>(Window::GetWidth()), static_cast<float>(Window::GetHeight())),
			Color(0.0f, 0.0f, 0.0f, town.Fade));
		SpriteRenderer::End();
	}

	DebugUI::RegisterDebugFunction([this]()
		{
			m_GameObjectManager.DrawDebugUI();
		});
}

//=====================================================
// Change State
//=====================================================
void TownScene::ChangeState(
	TownSceneState state)
{
	if (m_CurrentState ==
		state)
	{
		return;
	}

	m_CurrentState =
		state;

	// 場所ごとのBGM
	switch (state)
	{
	case TownSceneState::Castle:
	{
		auto* audio =
			m_GameObjectManager.
			FindByName(
				"TownBGM")->
			GetComponent<
			AudioSourceComponent>();
		audio->SetSoundPath(
			L"Assets/Sound/BGM/王城_BGM.wav");
		audio->Play();
		break;
	}
	case TownSceneState::Market:
	{
		auto* audio =
			m_GameObjectManager.
			FindByName(
				"TownBGM")->
			GetComponent<
			AudioSourceComponent>();
		audio->SetSoundPath(
			L"Assets/Sound/BGM/市場_BGM.wav");
		audio->Play();
		break;
	}
	case TownSceneState::Tavern:
	{
		auto* audio =
			m_GameObjectManager.
			FindByName(
				"TownBGM")->
			GetComponent<
			AudioSourceComponent>();
		audio->SetSoundPath(
			L"Assets/Sound/BGM/酒場_BGM.wav");
		audio->Play();
		break;
	}
	case TownSceneState::GuildInterior:
	case TownSceneState::Reception:
	case TownSceneState::Shop:
	case TownSceneState::QuestBoard:
	case TownSceneState::QuestDetail:
	{
		auto* audio =
			m_GameObjectManager.
			FindByName(
				"TownBGM")->
			GetComponent<
			AudioSourceComponent>();
		const std::wstring currentPath =
			audio->GetSoundPath();
		if (currentPath !=
			L"Assets/Sound/BGM/ギルド_BGM.wav")
		{
			audio->SetSoundPath(
				L"Assets/Sound/BGM/ギルド_BGM.wav");
			audio->Play();
		}
		break;
	}
	case TownSceneState::Inn:
	{
		auto* audio =
			m_GameObjectManager.
			FindByName(
				"TownBGM")->
			GetComponent<
			AudioSourceComponent>();
		audio->SetSoundPath(
			L"Assets/Sound/BGM/宿屋_BGM.wav");
		audio->Play();
		break;
	}
	default:
		auto* audio =
			m_GameObjectManager.
			FindByName(
				"TownBGM")->
			GetComponent<
			AudioSourceComponent>();
		audio->SetSoundPath(
			L"Assets/Sound/BGM/Town_BGM.wav");
		audio->SetVolume(0.8f);
		audio->Play();
		break;
	}

	//=================================================
	// Quest Selection
	//=================================================

	// QuestDetailへ移動するときだけ
	// QuestBoardで選択したQuestを保持する。
	if (state !=
		TownSceneState::QuestDetail)
	{
		m_SelectedQuest =
			nullptr;
	}

	if (state == TownSceneState::QuestBoard)
		QUEST_MANAGER.EnsureOffers();

	m_IsQuestAcceptPending =
		false;

	//=================================================
	// Town UI
	//=================================================

	if (m_UI && state != TownSceneState::Overview)
	{
		m_UI->ApplyState(
			state);
	}

	//=================================================
	// Guild Quest UI
	//=================================================

	if (m_GuildQuestUI)
	{
		m_GuildQuestUI->ApplyState(
			state,
			m_SelectedQuest);
	}
}

//=====================================================
// Town Overview
//=====================================================

void TownScene::UpdateTownOverview()
{
	auto& town = *m_Diorama;
	const Vector2 mouse = INPUT_MANAGER.GetMousePosition();
	int hovered = -1;
	for (std::size_t i = 0; i < TownShortcutCount; ++i)
	{
		const auto rect = ShortcutRect(i);
		if (mouse.x >= rect.Position.x && mouse.x < rect.Position.x + rect.Size.x &&
			mouse.y >= rect.Position.y && mouse.y < rect.Position.y + rect.Size.y)
		{
			hovered = static_cast<int>(i);
			break;
		}
	}

	if (hovered != town.Hovered && hovered >= 0)
		town.SelectSound->PlayOneShot(0.16f);
	town.Hovered = hovered;
	if (hovered < 0 || !INPUT_MANAGER.IsMousePressed(MouseButton::Left))
		return;

	const auto& selected = TownShortcuts[hovered];
	town.From = town.Current;
	town.To = town.FacilityPresets[hovered];
	town.Destination = selected.State;
	town.Gate = selected.IsGate;
	town.ShopFromGuild = false;
	town.Hovered = -1;
	town.SelectSound->PlayOneShot(0.7f);
	town.Begin(TownDiorama::Phase::Focus);
}

void TownScene::UpdateTownTransition(float seconds)
{
	auto& town = *m_Diorama;
	using Phase = TownDiorama::Phase;

	// 完全に暗転したフレームを表示した後でFieldSceneへ切り替える。
	if (town.Motion == Phase::Departing && town.Fade >= 1.0f)
	{
		SceneManager::SetCurrentScene("FieldScene");
		return;
	}

	town.Elapsed += seconds;
	switch (town.Motion)
	{
	case Phase::Focus:
	case Phase::Return:
	{
		const float t = TownEase(town.Elapsed / TownPanSeconds);
		town.Current.Position = town.From.Position +
			(town.To.Position - town.From.Position) * t;
		town.Current.Target = town.From.Target +
			(town.To.Target - town.From.Target) * t;
		if (town.Motion == Phase::Return)
			town.Fade = 1.0f - TownEase(town.Elapsed / TownFadeSeconds);
		if (town.Elapsed >= TownPanSeconds)
		{
			if (town.Motion == Phase::Return)
				town.Begin(Phase::Ready);
			else
				town.Begin(town.Gate ? Phase::Departing : Phase::FadeToInterior);
		}
		break;
	}
	case Phase::FadeToInterior:
		town.Fade = TownEase(town.Elapsed / TownFadeSeconds);
		if (town.Elapsed >= TownFadeSeconds)
		{
			if (town.Destination == TownSceneState::Inn)
			{
				// 宿屋の回復と保存は従来どおり、宿屋への入場時にだけ行う。
				for (auto& [id, player] : SAVE_MANAGER.Data().Players)
				{
					player.HP = player.MaxHP;
					player.MP = player.MaxMP;
				}
				SAVE_MANAGER.Save();
			}
			ChangeState(town.Destination);
			town.Interior = true;
			town.Begin(Phase::RevealInterior);
		}
		break;
	case Phase::RevealInterior:
		town.Fade = 1.0f - TownEase(town.Elapsed / TownFadeSeconds);
		if (town.Elapsed >= TownFadeSeconds)
			town.Begin(Phase::Ready);
		break;
	case Phase::FadeToTown:
		town.Fade = TownEase(town.Elapsed / TownFadeSeconds);
		if (town.Elapsed >= TownFadeSeconds)
		{
			ChangeState(TownSceneState::Overview);
			town.Interior = false;
			town.From = town.Current;
			town.To = town.Overview;
			town.Begin(Phase::Return);
		}
		break;
	case Phase::Departing:
		town.Fade = TownEase(town.Elapsed / DepartureFadeSeconds);
		break;
	case Phase::Ready:
		break;
	}
}

void TownScene::ReturnToOverview()
{
	m_Diorama->Begin(TownDiorama::Phase::FadeToTown);
}

void TownScene::DrawTownShortcuts()
{
	const auto& town = *m_Diorama;
	if (town.Solid)
	{
		SpriteRenderer::Begin();
		for (std::size_t i = 0; i < TownShortcutCount; ++i)
		{
			const auto rect = ShortcutRect(i);
			const bool hovered = town.Hovered == static_cast<int>(i);
			SpriteRenderer::Draw(town.Solid.Get(), rect.Position, rect.Size,
				hovered ? Color(1.0f, 0.83f, 0.46f, 1.0f) :
				Color(0.64f, 0.50f, 0.29f, 0.92f));
			SpriteRenderer::Draw(town.Solid.Get(), rect.Position + Vector2(2.0f, 2.0f),
				rect.Size - Vector2(4.0f, 4.0f), Color(0.06f, 0.09f, 0.15f, 0.95f));
		}
		SpriteRenderer::End();
	}

	FontRenderer::Begin();
	for (std::size_t i = 0; i < TownShortcutCount; ++i)
	{
		const auto rect = ShortcutRect(i);
		const float scale = rect.Size.y / 43.0f;
		FontRenderer::DrawText(TownShortcuts[i].Label, 18.0f * scale,
			rect.Position + Vector2(8.0f * scale, 9.0f * scale), rect.Size,
			Color(1.0f, 0.91f, 0.68f, 1.0f));
	}
	FontRenderer::End();
}

//=====================================================
// Guild Interior
//=====================================================

void TownScene::UpdateGuildInterior()
{
	if (!m_UI)
	{
		return;
	}

	if (m_UI->IsReceptionClicked())
	{
		ChangeState(
			TownSceneState::Reception);

		return;
	}

	if (m_UI->IsShopClicked())
	{
		m_Diorama->ShopFromGuild = true;
		ChangeState(
			TownSceneState::Shop);

		return;
	}

	if (m_UI->IsQuestBoardClicked())
	{
		ChangeState(
			TownSceneState::QuestBoard);

		return;
	}

	if (m_UI->IsGuildBackClicked())
	{
		ReturnToOverview();

		return;
	}
}

//=====================================================
// Reception
//=====================================================

void TownScene::UpdateReception()
{
	if (!m_UI ||
		!m_GuildQuestUI)
	{
		return;
	}

	//=================================================
	// Quest Select
	//=================================================

	Quest* clickedQuest =
		m_GuildQuestUI->
		GetClickedReceptionQuest();

	if (clickedQuest)
	{
		m_SelectedQuest =
			clickedQuest;

		m_GuildQuestUI->
			SetSelectedQuest(
				m_SelectedQuest);

		// 選択だけなので
		// State遷移はしない。
	}

	//=================================================
	// Report
	//=================================================

	if (m_GuildQuestUI->
		IsReportClicked())
	{
		if (ReportSelectedQuest())
		{
			//=========================================
			// 報告成功
			//=========================================

			m_GuildQuestUI->
				SetSelectedQuest(
					nullptr);

			// CompletedになったQuestを
			// Reception一覧から除外する。
			m_GuildQuestUI->
				RefreshReception();

			return;
		}
	}

	//=================================================
	// Back
	//=================================================

	if (m_UI->
		IsReceptionBackClicked())
	{
		m_SelectedQuest =
			nullptr;

		ChangeState(
			TownSceneState::GuildInterior);

		return;
	}
}

//=====================================================
// Guild Shop
//=====================================================

void TownScene::UpdateShop()
{
	if (!m_UI)
	{
		return;
	}

	//=================================================
	// TODO
	//
	// Monster素材等の専門買取を
	// Item / Inventory完成後に実装する。
	//=================================================

	if (m_UI->
		IsShopBackClicked())
	{
		if (m_Diorama->ShopFromGuild)
			ChangeState(TownSceneState::GuildInterior);
		else
			ReturnToOverview();

		return;
	}
}

//=====================================================
// Quest Board
//=====================================================

void TownScene::UpdateQuestBoard()
{
	if (!m_UI ||
		!m_GuildQuestUI)
	{
		return;
	}

	//=================================================
	// QuestPaper Click
	//=================================================

	Quest* clickedQuest =
		m_GuildQuestUI->
		GetClickedBoardQuest();

	if (clickedQuest)
	{
		m_SelectedQuest =
			clickedQuest;

		ChangeState(
			TownSceneState::QuestDetail);

		return;
	}

	//=================================================
	// Back
	//=================================================

	if (m_UI->
		IsQuestBoardBackClicked())
	{
		ChangeState(
			TownSceneState::GuildInterior);

		return;
	}
}

//=====================================================
// Quest Detail
//=====================================================

void TownScene::UpdateQuestDetail(
	uint64_t delta)
{
	(void)delta;

	if (!m_UI ||
		!m_GuildQuestUI ||
		!m_SelectedQuest)
	{
		return;
	}

	//=================================================
	// Sign
	//=================================================

	if (!m_IsQuestAcceptPending &&
		m_UI->IsQuestSignClicked())
	{
		// Inactiveのみ受注可能。
		if (m_SelectedQuest->GetState() ==
			QuestState::Inactive)
		{
			m_IsQuestAcceptPending =
				true;

			m_GuildQuestUI->
				StartAcceptEffect();

			return;
		}
	}

	//=================================================
	// Stamp Effect Finished
	//=================================================

	if (m_IsQuestAcceptPending &&
		m_GuildQuestUI->
		ConsumeAcceptEffectFinished())
	{
		AcceptSelectedQuest();

		m_IsQuestAcceptPending =
			false;

		ChangeState(
			TownSceneState::QuestBoard);

		return;
	}

	//=================================================
	// Back
	//=================================================

	if (!m_IsQuestAcceptPending &&
		m_UI->
		IsQuestDetailBackClicked())
	{
		ChangeState(
			TownSceneState::QuestBoard);

		return;
	}
}

//=====================================================
// Accept Selected Quest
//=====================================================

void TownScene::AcceptSelectedQuest()
{
	if (!m_SelectedQuest)
	{
		return;
	}

	if (m_SelectedQuest->GetState() !=
		QuestState::Inactive)
	{
		return;
	}

	if (!QUEST_MANAGER.AcceptQuest(*m_SelectedQuest))
		return;
	SAVE_MANAGER.Save();

	OutputDebugStringA(
		"[Guild] Quest Accepted: ");

	OutputDebugStringA(
		m_SelectedQuest->
		GetName().c_str());

	OutputDebugStringA(
		"\n");
}

//=====================================================
// Report Selected Quest
//=====================================================

bool TownScene::ReportSelectedQuest()
{
	if (!m_SelectedQuest)
	{
		return false;
	}

	//=================================================
	// State Check
	//=================================================

	if (m_SelectedQuest->GetState() !=
		QuestState::ReadyToReport)
	{
		return false;
	}

	//=================================================
	// Report
	//=================================================

	int reward = 0;
	if (!QUEST_MANAGER.ReportQuest(*m_SelectedQuest, reward))
	{
		return false;
	}

	OutputDebugStringA(
		"[Guild] Quest Reported: ");

	// Gold belongs to the game session, not the quest board.
	auto& gold = SAVE_MANAGER.Data().Gold;
	const int maxGold = (std::numeric_limits<int>::max)();
	gold += reward > maxGold - gold ? maxGold - gold : reward;
	SAVE_MANAGER.Save();

	OutputDebugStringA(
		m_SelectedQuest->
		GetName().c_str());

	OutputDebugStringA(
		"\n");

	// 完了Questは選択解除。
	m_SelectedQuest =
		nullptr;

	return true;
}

//=====================================================
// Inn
//=====================================================

void TownScene::UpdateInn()
{
	if (!m_UI)
	{
		return;
	}

	if (m_UI->IsInnBackClicked())
	{
		ReturnToOverview();

		return;
	}
}

//=====================================================
// Tavern
//=====================================================

void TownScene::UpdateTavern()
{
	if (!m_UI)
	{
		return;
	}

	if (m_UI->IsTavernBackClicked())
	{
		ReturnToOverview();

		return;
	}
}

//=====================================================
// Market
//=====================================================

void TownScene::UpdateMarket()
{
	if (!m_UI)
	{
		return;
	}

	if (m_UI->IsMarketBackClicked())
	{
		ReturnToOverview();

		return;
	}
}

//=====================================================
// Castle
//=====================================================

void TownScene::UpdateCastle()
{
	if (!m_UI)
	{
		return;
	}

	if (m_UI->IsCastleBackClicked())
	{
		ReturnToOverview();

		return;
	}
}
