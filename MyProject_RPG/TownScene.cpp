#include "TownScene.h"
#include "SceneSound.h"

#include "TownSceneUI.h"
#include "CharacterPortraitComponent.h"
#include "GuildQuestUI.h"

#include "QuestManager.h"
#include "SaveManager.h"
#include "InputManager.h"
#include <limits>
#include <utility>
#include "SceneManager.h"

#include "SpriteRenderer.h"
#include "FontRenderer.h"

#include "AudioSourceComponent.h"

#include "DebugUI.h"

#include <memory>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>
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
	constexpr float TownWalkSpeed = 5.4f;
	constexpr float TownPartySpacing = 1.0f;
	constexpr float TownCameraFollow = 5.0f;
	constexpr float TownFadeSeconds = 0.16f;
	constexpr float DepartureFadeSeconds = 0.42f;
	constexpr int TownWidth = 24;
	constexpr int TownDepth = 28;
	constexpr float TownCellSize = 2.0f;

	constexpr int InnPrice = 50;
	constexpr int MaterialPrice = 15;
	constexpr int PotionBuyPrice = 30;
	constexpr int PotionSellPrice = 15;
	constexpr int TownMaxValue = (std::numeric_limits<int>::max)();

	// 施設パネルの入力と描画で、基準解像度から同じ座標を使う。
	Vector2 FacilityPoint(float x, float y)
	{
		return Vector2(x * Window::GetWidth() / 1280.0f, y * Window::GetHeight() / 720.0f);
	}

	struct TownCameraPreset
	{
		Vector3 Position;
		Vector3 Target;
	};

	struct TownShortcut
	{
		const wchar_t* Label;
		TownSceneState State;
		GridPosition FacingCell; // 到着時の向き。モデルの配置とは独立。
		bool IsGate;
		GridPosition Junction;
		GridPosition Approach;
		GridPosition Entrance;
		const char* Icon;
	};

	// 広場から見て、奥の街道に城門、左右に施設を置く。
	const TownShortcut TownShortcuts[] = {
		{ L"冒険者ギルド", TownSceneState::GuildInterior, {15,12}, false, {12,10}, {15,10}, {15,11}, "Assets/Textures/Town/UI_ギルドA.png" },

		{ L"酒場", TownSceneState::Tavern, {8,7}, false, {12,7}, {10,7}, {9,7}, "Assets/Textures/Town/UI_酒場A.png" },
		{ L"宿屋", TownSceneState::Inn, {16,8}, false, {12,8}, {14,8}, {15,8}, "Assets/Textures/Town/UI_宿屋A.png" },
		{ L"市場", TownSceneState::Market, {18,14}, false, {12,14}, {16,14}, {17,14}, "Assets/Textures/Town/UI_市場A.png" },
		{ L"王城", TownSceneState::Castle, {7,17}, false, {12,17}, {9,17}, {8,17}, "Assets/Textures/Town/UI_王城A.png" },
		{ L"城門・出発", TownSceneState::Overview, {12,18}, true, {12,16}, {12,17}, {12,18}, "Assets/Textures/Town/UI_城門A.png" },
	};

	// 描画するモデルの初期値。Positionはワールド座標、Yaw/Pitchはラジアン。
	struct TownModelPlacement
	{
		const char* Name;
		const char* Model;
		Vector3 Position;
		float Scale;
		float Yaw;
		float Pitch;
		float CameraRadius;
		const char* Texture = nullptr;
		const char* SecondTexture = nullptr;
	};

	const TownModelPlacement TownModels[] = {
		{ "TownGuild", "Assets/Models/Town/Guild.fbx",
		  { 30.6f, 3.0f, 25.3f }, 3.000000f, -2.6529f, -1.6f, 2.30f,
		"Assets/Models/Town/Guild_Tex.png"},

		{ "TownTavern", "Assets/Models/Town/Tavern.fbx",
		  { 13.5f, 3.6f, 13.9f }, 4.0f, 1.25f, -1.6f, 2.05f ,
		"Assets/Models/Town/Tavern_Tex.png"},
		{ "TownInn", "Assets/Models/Town/Inn.fbx",
		 { 33.25f, 2.55f, 14.75f }, 4.0f, -1.279518f, -1.6f, 1.95f ,
		"Assets/Models/Town/Inn_Tex.png"},
		{ "TownMarket", "Assets/Models/Town/Market.fbx",
		  { 36.95f, 3.0f, 28.0f }, 3.0f, -1.504771f, -1.6f, 1.70f ,
		"Assets/Models/Town/Market.png"},
		{ "TownCastle", "Assets/Models/Town/Castle.fbx",
		 { 10.0f, 6.6f, 34.0f }, 7.0f, 1.574793f, -1.6f, 2.60f,
		"Assets/Models/Town/Castle_Tex.png"},
		  // 城門・城壁を追加・差し替えするときはここへ行を追加する。
		  { "TownGateWest", "Assets/Models/Town/TownGate.fbx",
			{ 22.95f, 4.85f, 27.45f }, 30.0f, 0.0f, -1.6f, 1.8f,
		"Assets/Models/Town/TownGate.png"},
		 // { "TownGateEast", "Assets/Models/Town/TownGate.fbx",
			//{ 28.0f, 0.0f, 36.0f }, 1.5f, 0.0f, -1.6f, 1.8f },
		  { "TownPlazaRock", "Assets/Models/Nature/Rock_1.fbx",
			{ 16.0f, 0.0f, 20.0f }, 1.35f, 0.0f, -1.6f, 0.0f,
			"Assets/Models/Nature/Rocks.png" },
	};

	// 同じFBXを使う並木も、個々の配置はワールド座標で管理する。
	const Vector3 TownTrees[] = {
		{ 10.0f, 0.0f, 16.0f },
		{ 12.0f, 0.0f, 22.0f },
		{ 16.0f, 0.0f, 28.0f },
		{ 34.0f, 0.0f, 16.0f },
		{ 34.0f, 0.0f, 22.0f },
		{ 38.0f, 0.0f, 24.0f },
		{ 18.0f, 0.0f, 38.0f },
		{ 30.0f, 0.0f, 38.0f },
		{ 34.0f, 0.0f, 42.0f },
		{ 14.0f, 0.0f, 44.0f },
		{ 8.0f, 0.0f, 34.0f },
		{ 10.0f, 0.0f, 42.0f },
		{ 12.0f, 0.0f, 50.0f },
		{ 18.0f, 0.0f, 50.0f },
		{ 22.0f, 0.0f, 52.0f },
		{ 28.0f, 0.0f, 52.0f },
		{ 34.0f, 0.0f, 50.0f },
		{ 40.0f, 0.0f, 46.0f },
		{ 42.0f, 0.0f, 38.0f },
		{ 44.0f, 0.0f, 30.0f },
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
			Vector2((414.0f + 66.0f * static_cast<float>(index)) * sx, 652.0f * sy),
			Vector2(56.0f * sx, 54.0f * sy)
		};
	}
}

struct TownScene::TownDiorama
{
	enum class Phase {
		Ready, Moving, FadeToInterior, RevealInterior,
		FadeToTown, RevealTown, WalkingOut, Departing
	};

	// Objectsは参照先のTerrain/Visibilityより先に破棄される。
	TerrainMapData TerrainData;
	VisibilityMap VisibleMap;
	VisibilityTexture VisibleTexture;
	GridMap Grid;
	GameObjectManager Objects;
	CameraComponent* Camera = nullptr;
	TerrainRendererComponent* Terrain = nullptr;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> Solid;
	TownCameraPreset Current{};
	std::array<GameObject*, 3> Party{};
	std::array<Vector3, 3> PartyPositions{};
	std::array<bool, 3> Walking{};
	std::array<std::shared_ptr<Texture>, TownShortcutCount> Icons{};
	struct PlacedModel
	{
		TownModelPlacement Initial;
		TransformComponent* Transform;
	};
	std::vector<PlacedModel> PlacedModels;
	std::vector<Vector3> Route;
	Vector3 TravelDirection{ 0.0f, 0.0f, 1.0f };
	Vector3 Plaza{};
	float RouteDistance = 0.0f;
	float Travel = 0.0f;
	Phase Motion = Phase::Ready;
	// -1は広場。移動中は実際の現在地と目的地を別々に保持する。
	int CurrentLocation = -1;
	int SelectedLocation = -1;
	bool Interior = false;
	bool MarketStoreOpen = false;
	const wchar_t* FacilityMessage = L"";
	std::wstring QuestFeedback;
	float QuestFeedbackSeconds = 0.0f;
	SoundHandle WalkSound{};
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

	SceneLoadTask InitializeInSteps()
	{
		auto* cameraObject = Objects.Create<GameObject>();
		cameraObject->SetName("TownCamera");
		cameraObject->AddComponent<TransformComponent>();
		Camera = cameraObject->AddComponent<CameraComponent>();
		Camera->SetFieldOfView(49.0f);
		Camera->SetFarClip(110.0f);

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
			co_return;
		}

		Plaza = Grid.GridToWorld({ 12, 10 });
		PartyPositions = { Plaza, Plaza + Vector3(-0.35f, 0.0f, -1.0f),
			Plaza + Vector3(0.35f, 0.0f, -2.0f) };
		for (std::size_t i = 0; i < TownShortcutCount; ++i)
		{
			if (TownShortcuts[i].Icon)
				Icons[i] = RESOURCE_MANAGER.LoadTexture(TownShortcuts[i].Icon);
		}

		for (int z = 0; z < TownDepth; ++z)
		{
			for (int x = 0; x < TownWidth; ++x)
			{
				TerrainCellData cell{};
				cell.Position = { x, z };
				const bool road = x == 11 || x == 12;
				const bool square = x >= 9 && x <= 15 && z >= 8 && z <= 11;
				bool branch = false;
				for (const auto& shortcut : TownShortcuts)
				{
					branch = branch || OnRoad(cell.Position, shortcut.Junction, shortcut.Approach) ||
						OnRoad(cell.Position, shortcut.Approach, shortcut.Entrance);
				}
				cell.Type = road || square || branch ? TerrainType::Dirt : TerrainType::Grass;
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
		co_await std::suspend_always{};
		const bool terrainBuilt = Terrain->BuildTerrain();
		co_yield 1.0f / 3.0f; // 町の地形メッシュ完了
		if (terrainBuilt &&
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
				co_await std::suspend_always{};
				renderer->BuildGrass(Terrain->GetChunks());
			}
		}

		co_yield 2.0f / 3.0f; // 草と可視範囲の準備完了
		for (const auto& model : TownModels)
		{
			co_await std::suspend_always{};
			AddPlacedModel(model);
		}

		for (const auto& position : TownTrees)
		{
			AddPlacedModel({ "TownTree", "Assets/Models/Nature/NormalTree_1.fbx",
				position, 1.2f, 0.0f, -1.6f, 0.0f,
				"Assets/Models/Nature/BirchTree_Bark.png", "Assets/Models/Nature/Grass.png" });
		}

		// 現在のFieldと同じWarrior/Ranger/Wizardのモデルを表示する。
		Party[0] = AddModel("TownWarrior", "Assets/Models/Character/Player/Warrior.fbx",
			PartyPositions[0], 0.01f, 0.0f, 0.0f,
			"Assets/Models/Character/Player/Warrior_Texture.png",
			"Assets/Models/Character/Player/Warrior_Sword_Texture.png");
		Party[1] = AddModel("TownRanger", "Assets/Models/Character/Player/Ranger.fbx",
			PartyPositions[1], 0.01f, 0.0f, 0.0f,
			"Assets/Models/Character/Player/Ranger_Texture.png",
			"Assets/Models/Character/Player/Ranger_Bow_Texture.png");
		Party[2] = AddModel("TownWizard", "Assets/Models/Character/Player/Wizard.fbx",
			PartyPositions[2], 0.01f, 0.0f, 0.0f,
			"Assets/Models/Character/Player/Wizard_Texture.png");

		UpdateCamera(1.0f);
		Objects.Initialize();
		PlayIdle(Party[0], AnimationID::IdleWeapon);
		PlayIdle(Party[1], AnimationID::Idle);
		PlayIdle(Party[2], AnimationID::IdleAttacking);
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

	static bool OnRoad(const GridPosition& cell, const GridPosition& a, const GridPosition& b)
	{
		return cell.X >= (std::min)(a.X, b.X) && cell.X <= (std::max)(a.X, b.X) &&
			cell.Y >= (std::min)(a.Y, b.Y) && cell.Y <= (std::max)(a.Y, b.Y);
	}

	void AddPlacedModel(const TownModelPlacement& model)
	{
		auto* object = AddModel(model.Name, model.Model, model.Position, model.Scale,
			model.Pitch, model.Yaw, model.Texture, model.SecondTexture);
		if (object)
			PlacedModels.push_back({ model, object->GetComponent<TransformComponent>() });
	}

#ifdef _DEBUG
	void DrawModelPlacement()
	{
		if (ImGui::Begin("Town Model Placement"))
		{
			for (std::size_t i = 0; i < PlacedModels.size(); ++i)
			{
				auto& model = PlacedModels[i];
				auto* transform = model.Transform;
				ImGui::PushID(static_cast<int>(i));
				if (ImGui::TreeNode(model.Initial.Name))
				{
					const auto position = transform->GetPosition();
					float xyz[] = { position.x, position.y, position.z };
					if (ImGui::DragFloat3("Position XYZ", xyz, 0.05f))
						transform->SetPosition(xyz[0], xyz[1], xyz[2]);

					float scale = transform->GetScale().x;
					if (ImGui::DragFloat("Scale", &scale, 0.01f, 0.01f, 100.0f))
						transform->SetScale((std::max)(scale, 0.01f));

					// ImGuiでは度数法、Transformと配置表ではラジアンを使う。
					auto rotation = transform->GetRotation();
					float yawDegrees = DirectX::XMConvertToDegrees(rotation.y);
					if (ImGui::DragFloat("Yaw (deg)", &yawDegrees, 0.5f))
					{
						rotation.y = DirectX::XMConvertToRadians(yawDegrees);
						transform->SetRotation(rotation);
					}

					if (ImGui::Button("Reset"))
					{
						transform->SetPosition(model.Initial.Position);
						transform->SetScale(model.Initial.Scale);
						transform->SetRotation(model.Initial.Pitch, model.Initial.Yaw, 0.0f);
					}
					ImGui::SameLine();
					if (ImGui::Button("Copy placement"))
					{
						const auto current = transform->GetPosition();
						char values[192];
						std::snprintf(values, sizeof(values),
							"{ %.6ff, %.6ff, %.6ff }, %.6ff, %.6ff",
							current.x, current.y, current.z, transform->GetScale().x,
							transform->GetRotation().y);
						ImGui::SetClipboardText(values);
					}
					ImGui::TreePop();
				}
				ImGui::PopID();
			}
		}
		ImGui::End();
	}
#endif

	float PlacementCameraRadius(const PlacedModel& placement) const
	{
		const Vector3 scale = placement.Transform->GetScale();
		const float horizontalScale = (std::max)(std::abs(scale.x), std::abs(scale.z));
		return placement.Initial.CameraRadius * horizontalScale / placement.Initial.Scale;
	}

	// 近クリップ面の余裕を含む簡易円柱。建物FBX差し替え時は半径も調整する。
	float CameraClearDistance(const Vector3& pivot, float x, float z, float distance) const
	{
		for (const auto& model : PlacedModels)
		{
			if (model.Initial.CameraRadius <= 0.0f)
				continue;
			const Vector3 center = model.Transform->GetPosition();
			const float dx = center.x - pivot.x;
			const float dz = center.z - pivot.z;
			const float projected = dx * x + dz * z;
			const float radius = PlacementCameraRadius(model) + 0.30f;
			const float radial = dx * dx + dz * dz - radius * radius;
			const float discriminant = projected * projected - radial;
			if (discriminant <= 0.0f)
				continue;

			// 入口の足元が簡易円柱に入る場合、建物から離れる方向は使える。
			if (radial <= 0.0f)
			{
				if (projected > 0.0f)
					return 0.0f;
				continue;
			}
			const float hit = projected - std::sqrt(discriminant);
			if (hit >= 0.0f)
				distance = (std::min)(distance, hit);
		}
		return distance;
	}

	bool CameraEyeClear(const Vector3& eye) const
	{
		for (const auto& model : PlacedModels)
		{
			if (model.Initial.CameraRadius <= 0.0f)
				continue;
			const Vector3 center = model.Transform->GetPosition();
			const float x = eye.x - center.x;
			const float z = eye.z - center.z;
			const float radius = PlacementCameraRadius(model) + 0.20f;
			if (x * x + z * z < radius * radius)
				return false;
		}
		return true;
	}

	void UpdateCamera(float follow)
	{
		const Vector3 leader = PartyPositions.front();
		const Vector3 pivot = leader + Vector3(0.0f, 1.4f, 0.0f);
		Vector3 heading = TravelDirection;
		if (Motion == Phase::Ready && CurrentLocation >= 0 &&
			!TownShortcuts[CurrentLocation].IsGate)
		{
			const auto& facility = TownShortcuts[CurrentLocation];
			heading = Grid.GridToWorld(facility.FacingCell) - leader;
		}

		// 進行方向の斜め後方を優先し、建物に近ければ左右の空いた方向を探す。
		constexpr float viewDistance = 5.0f;
		const float preferred = std::atan2(-heading.x, -heading.z) - 0.48f;
		const float angles[] = { 0.0f, 0.65f, -0.65f, 1.3f, -1.3f, 2.0f, -2.0f, 3.14f };
		float bestScore = -100.0f;
		Vector3 desired = pivot + Vector3(0.0f, 2.8f, -0.10f);
		for (float offset : angles)
		{
			const float x = std::sin(preferred + offset);
			const float z = std::cos(preferred + offset);
			const float clear = CameraClearDistance(pivot, x, z, viewDistance);
			if (clear < 1.4f)
				continue;

			const Vector3 candidate = pivot + Vector3(x * clear, 1.65f, z * clear);
			if (!CameraEyeClear(candidate))
				continue;
			const float score = clear - std::abs(offset) * 0.30f -
				(candidate - Current.Position).Length() * 0.12f;
			if (score > bestScore)
			{
				bestScore = score;
				desired = candidate;
			}
		}

		Vector3 eye = Current.Position + (desired - Current.Position) * follow;
		// 補間途中の座標も検査し、建物を横切る場合は距離を詰めて回り込む。
		const Vector3 horizontal(eye.x - pivot.x, 0.0f, eye.z - pivot.z);
		const float length = horizontal.Length();
		if (length > 0.001f)
		{
			const float clear = CameraClearDistance(pivot, horizontal.x / length,
				horizontal.z / length, length);
			if (clear < 1.4f)
				eye = desired;
			else if (clear < length)
				eye = pivot + horizontal * (clear / length) + Vector3(0.0f, eye.y - pivot.y, 0.0f);
		}

		Current.Position = CameraEyeClear(eye) ? eye : desired;
		Current.Target = pivot;
	}

	void AppendWaypoint(const Vector3& point)
	{
		const float length = (point - Route.back()).Length();
		if (length > 0.001f)
		{
			Route.push_back(point);
			RouteDistance += length;
		}
	}

	void StopWalkSound()
	{
		if (WalkSound.IsValid())
		{
			SOUND_MANAGER.Stop(WalkSound);
			WalkSound = {};
		}
	}

	void StartRoute(bool depart)
	{
		StopWalkSound();
		WalkSound = SceneSound::Play(SceneSound::TownWalk, 0.25f, true);
		Route.clear();
		Route.push_back(PartyPositions.front());
		RouteDistance = 0.0f;
		Travel = 0.0f;

		if (depart)
		{
			AppendWaypoint(Grid.GridToWorld({ 12, 20 }));
			AppendWaypoint(Grid.GridToWorld({ 12, 22 }));
			Begin(Phase::WalkingOut);
			return;
		}

		// 施設から最寄りの分岐へ出て、街道を目的地の分岐まで進む。
		if (CurrentLocation >= 0)
		{
			const auto& origin = TownShortcuts[CurrentLocation];
			AppendWaypoint(Grid.GridToWorld(origin.Approach));
			AppendWaypoint(Grid.GridToWorld(origin.Junction));
		}
		const auto& destination = TownShortcuts[SelectedLocation];
		AppendWaypoint(Grid.GridToWorld(destination.Junction));
		AppendWaypoint(Grid.GridToWorld(destination.Approach));
		AppendWaypoint(Grid.GridToWorld(destination.Entrance));
		Begin(Phase::Moving);
	}

	Vector3 RoutePosition(float distance) const
	{
		for (std::size_t i = 1; i < Route.size(); ++i)
		{
			const Vector3 segment = Route[i] - Route[i - 1];
			const float length = segment.Length();
			if (distance <= length)
				return Route[i - 1] + segment * (distance / length);
			distance -= length;
		}
		return Route.back();
	}

	void SetWalking(std::size_t i, bool walk)
	{
		if (Walking[i] == walk)
			return;

		Walking[i] = walk;
		if (!walk)
		{
			PlayIdle(Party[i], i == 0 ? AnimationID::IdleWeapon : AnimationID::Idle);
			return;
		}

		auto* animator = Party[i] ? Party[i]->GetComponent<AnimatorComponent>() : nullptr;
		if (!animator)
			return;
		if (animator->HasAnimation(AnimationID::Run))
			animator->PlayAnimation(AnimationID::Run, true, 0.10f);
		else if (animator->HasAnimation(AnimationID::Walk))
			animator->PlayAnimation(AnimationID::Walk, true, 0.10f);
	}

	bool AdvanceParty(float seconds)
	{
		Travel = (std::min)(RouteDistance, Travel + TownWalkSpeed * seconds);
		bool arrived = Travel >= RouteDistance;
		for (std::size_t i = 0; i < Party.size(); ++i)
		{
			const float delayedDistance = Travel - static_cast<float>(i) * TownPartySpacing;
			if (delayedDistance <= 0.0f)
				continue;

			// 同じ経路を距離差で追い、入口前でも間隔を残す。
			const Vector3 desired = RoutePosition(delayedDistance);
			const Vector3 displacement = desired - PartyPositions[i];
			const float distance = displacement.Length();
			const float step = TownWalkSpeed * seconds * (i == 0 ? 1.0f : 1.20f);
			auto* transform = Party[i] ? Party[i]->GetComponent<TransformComponent>() : nullptr;
			if (distance > 0.001f && step > 0.0f)
			{
				PartyPositions[i] = distance <= step + 0.001f ? desired :
					PartyPositions[i] + displacement * (step / distance);
				if (i == 0)
					TravelDirection = displacement * (1.0f / distance);
				if (transform)
				{
					transform->SetPosition(PartyPositions[i]);
					transform->SetRotation(0.0f, std::atan2(displacement.x, displacement.z), 0.0f);
				}
			}
			const bool reached = distance <= step + 0.001f;
			SetWalking(i, !reached || Travel < RouteDistance);
			arrived = arrived && reached;
		}
		return arrived;
	}

	void FaceEntrance()
	{
		const auto& shortcut = TownShortcuts[CurrentLocation];
		Vector3 direction = Grid.GridToWorld(shortcut.FacingCell) -
			Grid.GridToWorld(shortcut.Entrance);
		if (shortcut.IsGate)
			direction = Vector3(0.0f, 0.0f, 1.0f);

		for (std::size_t i = 0; i < Party.size(); ++i)
		{
			if (Party[i])
				Party[i]->GetComponent<TransformComponent>()->SetRotation(
					0.0f, std::atan2(direction.x, direction.z), 0.0f);
			SetWalking(i, false);
		}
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

// ワーカー上ではD3D11 Deviceによるリソース生成まで。Contextは使用しない。
void TownScene::PreloadAssets(const std::atomic_bool& stop, ScenePreloadProgress& progress) const
{
	std::set<std::string> models = {
		"Assets/Models/Character/Player/Ranger.fbx",
		"Assets/Models/Character/Player/Warrior.fbx",
		"Assets/Models/Character/Player/Wizard.fbx",
		"Assets/Models/Nature/NormalTree_1.fbx",
	};
	std::set<std::string> textures = {
		"Assets/Models/Character/Player/Ranger_Bow_Texture.png",
		"Assets/Models/Character/Player/Ranger_Texture.png",
		"Assets/Models/Character/Player/Warrior_Sword_Texture.png",
		"Assets/Models/Character/Player/Warrior_Texture.png",
		"Assets/Models/Character/Player/Wizard_Texture.png",
		"Assets/Models/Nature/BirchTree_Bark.png",
		"Assets/Models/Nature/Grass.png",
		"Assets/Models/Nature/Rocks.png",
		"Assets/Models/Town/Castle_Tex.png",
		"Assets/Models/Town/Guild_Tex.png",
		"Assets/Models/Town/Inn_Tex.png",
		"Assets/Models/Town/Tavern_Tex.png",
		"Assets/Textures/Terrain/Grass01.png",
		"Assets/Textures/Terrain/GrassBlade.png",
		"Assets/Textures/Terrain/Rock01.png",
		"Assets/Textures/Terrain/Sand01.png",
	};
	for (const auto& model : TownModels)
	{
		models.emplace(model.Model);
		if (model.Texture)
			textures.emplace(model.Texture);
		if (model.SecondTexture)
			textures.emplace(model.SecondTexture);
	}
	RESOURCE_MANAGER.Preload(models, textures, stop, progress);
}

void TownScene::Initialize()
{
	auto steps = InitializeInSteps();
	while (!steps.Advance()) {}
}

SceneLoadTask TownScene::InitializeInSteps()
{
	m_Diorama = std::make_unique<TownDiorama>();
	auto world = m_Diorama->InitializeInSteps();
	while (!world.Advance())
		co_yield world.Progress() / 3.0f;
	co_yield 1.0f / 3.0f; // 地形・街並み・パーティの準備完了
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

	co_yield 2.0f / 3.0f; // 施設UIの準備完了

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
	}
}

void TownScene::OnActivated()
{
	// ロード画面の暗転後に町のBGMを開始する。
	if (auto* bgm = m_GameObjectManager.FindByName("TownBGM"))
		bgm->GetComponent<AudioSourceComponent>()->Play();
}

//=====================================================
// Finalize
//=====================================================

void TownScene::Finalize()
{
	if (m_Diorama)
	{
		m_Diorama->StopWalkSound();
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
	town.QuestFeedbackSeconds = (std::max)(0.0f, town.QuestFeedbackSeconds - seconds);
	if (town.Motion != TownDiorama::Phase::Ready)
	{
		// Field切替の直前にはTownが破棄されるため、この呼び出し後に参照しない。
		UpdateTownTransition(seconds);
		return;
	}

	if (town.Interior && !m_IsQuestAcceptPending &&
		(INPUT_MANAGER.IsKeyPressed(KeyCode::Escape) ||
			INPUT_MANAGER.IsMousePressed(MouseButton::Right)))
	{
		if (m_CurrentState == TownSceneState::Shop)
			ChangeState(TownSceneState::GuildInterior);
		else if (m_CurrentState == TownSceneState::Market && town.MarketStoreOpen)
		{
			town.MarketStoreOpen = false;
			town.FacilityMessage = L"";
		}
		else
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
		town.UpdateCamera(1.0f - std::exp(-TownCameraFollow * seconds));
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
		DrawFacilityContent(false);
		SpriteRenderer::End();

		FontRenderer::Begin();
		m_GameObjectManager.DrawFont();
		DrawFacilityContent(true);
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
		if (ready || town.Motion == TownDiorama::Phase::Moving)
			DrawTownShortcuts();
	}

	if (ready)
	{
		const auto status = L"第" + std::to_wstring(SAVE_MANAGER.Data().Day) +
			L"日　所持金 " + std::to_wstring(SAVE_MANAGER.Data().Gold) +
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
			m_Diorama->Objects.DrawDebugUI();
#ifdef _DEBUG
			if (!m_Diorama->Interior)
				m_Diorama->DrawModelPlacement();
#endif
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

	m_CurrentState = state;
	m_Diorama->FacilityMessage = L"";
	m_Diorama->MarketStoreOpen = false;
	m_Diorama->QuestFeedbackSeconds = 0.0f;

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
	else if (m_UI)
	{
		m_UI->ApplyPortraitState(state);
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
#ifdef _DEBUG
	// 配置ウィンドウ上のマウス操作を施設クリックにも使わない。
	if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse)
	{
		town.Hovered = -1;
		return;
	}
#endif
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
		SceneSound::Play(SceneSound::TownHover, 0.16f);
	town.Hovered = hovered;
	if (hovered < 0 || !INPUT_MANAGER.IsMousePressed(MouseButton::Left))
		return;

	town.SelectedLocation = hovered;

	// 同じ施設の入口に到着済みの場合だけ、入場または出発する。
	if (town.CurrentLocation == hovered)
	{
		if (TownShortcuts[hovered].IsGate)
		{
			SceneSound::Play(SceneSound::TownDepart);
			town.StartRoute(true);
		}
		else
		{
			SceneSound::Play(SceneSound::TownEnter);
			town.Begin(TownDiorama::Phase::FadeToInterior);
		}
		return;
	}
	SceneSound::Play(SceneSound::TownDestination);
	town.StartRoute(false);
}

void TownScene::UpdateTownTransition(float seconds)
{
	auto& town = *m_Diorama;
	using Phase = TownDiorama::Phase;

	// 完全に暗転したフレームを表示した後でFieldSceneへ切り替える。
	if (town.Motion == Phase::Departing && town.Fade >= 1.0f)
	{
		SceneManager::LoadScene("FieldScene");
		return;
	}

	town.Elapsed += seconds;
	switch (town.Motion)
	{
	case Phase::Moving:
	case Phase::WalkingOut:
	{
		const bool departing = town.Motion == Phase::WalkingOut;
		if (town.AdvanceParty(seconds))
		{
			town.StopWalkSound();
			if (!departing)
			{
				town.CurrentLocation = town.SelectedLocation;
				town.FaceEntrance();
				SceneSound::Play(SceneSound::TownArrive);
			}
			town.Begin(departing ? Phase::Departing : Phase::Ready);
		}
		town.UpdateCamera(1.0f - std::exp(-TownCameraFollow * seconds));
		break;
	}
	case Phase::FadeToInterior:
		town.Fade = TownEase(town.Elapsed / TownFadeSeconds);
		if (town.Elapsed >= TownFadeSeconds)
		{
			const auto destination = TownShortcuts[town.CurrentLocation].State;
			ChangeState(destination);
			town.Interior = true;
			town.Begin(Phase::RevealInterior);
		}
		break;
	case Phase::RevealInterior:
	case Phase::RevealTown:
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
			// 入場時の位置とカメラを保持したまま入口前を再表示する。
			town.Begin(Phase::RevealTown);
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
	m_Diorama->Hovered = -1;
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
			const bool hovered = town.Motion == TownDiorama::Phase::Ready &&
				town.Hovered == static_cast<int>(i);
			const bool selected = town.SelectedLocation == static_cast<int>(i);
			SpriteRenderer::Draw(town.Solid.Get(), rect.Position, rect.Size,
				(hovered || selected) ? Color(1.0f, 0.83f, 0.46f, 1.0f) :
				Color(0.64f, 0.50f, 0.29f, 0.92f));
			SpriteRenderer::Draw(town.Solid.Get(), rect.Position + Vector2(2.0f, 2.0f),
				rect.Size - Vector2(4.0f, 4.0f), Color(0.06f, 0.09f, 0.15f, 0.95f));
			if (town.Icons[i])
				SpriteRenderer::Draw(town.Icons[i]->GetShaderResourceView(), rect.Position + Vector2(4.0f, 4.0f),
					rect.Size - Vector2(8.0f, 8.0f), Color(1.0f, 1.0f, 1.0f, 1.0f));
		}
		SpriteRenderer::End();
	}

	FontRenderer::Begin();
	for (std::size_t i = 0; i < TownShortcutCount; ++i)
	{
		if (town.Icons[i])
			continue;
		const auto rect = ShortcutRect(i);
		FontRenderer::DrawText(std::wstring(TownShortcuts[i].Label, 1),
			22.0f * rect.Size.y / 54.0f, rect.Position + rect.Size * 0.24f, rect.Size,
			Color(1.0f, 0.91f, 0.68f, 1.0f));
	}

	const bool moving = town.Motion == TownDiorama::Phase::Moving;
	const int focus = moving ? town.SelectedLocation :
		(town.Hovered >= 0 ? town.Hovered : town.CurrentLocation);
	if (focus >= 0)
	{
		const auto rect = ShortcutRect(static_cast<std::size_t>(focus));
		std::wstring label = TownShortcuts[focus].Label;
		if (moving)
			label += L"へ移動中";
		else if (focus == town.CurrentLocation)
			label += TownShortcuts[focus].IsGate ? L"  再クリックで出発" : L"  再クリックで入る";
		else
			label += L"へ移動";
		FontRenderer::DrawText(label, 18.0f * rect.Size.y / 54.0f,
			Vector2(ShortcutRect(0).Position.x, rect.Position.y - rect.Size.y * 0.55f),
			Vector2(rect.Size.x * 8.0f, rect.Size.y), Color(1.0f, 0.91f, 0.68f, 1.0f));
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
			m_UI->SetActivePortraitExpression(PortraitExpression::Smile);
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
	if (m_UI->IsShopBackClicked())
	{
		ChangeState(TownSceneState::GuildInterior);
		return;
	}

	const int action = GetFacilityAction();
	if (action != 0 && action != 1)
		return;

	auto& data = SAVE_MANAGER.Data();
	const int count = action == 0 ? (std::min)(1, data.MonsterMaterials) : data.MonsterMaterials;
	if (count == 0)
	{
		m_Diorama->FacilityMessage = L"売却できる魔物素材がありません。";
		SceneSound::Play(SceneSound::Rejected);
		return;
	}
	if (count > (TownMaxValue - data.Gold) / MaterialPrice)
	{
		m_Diorama->FacilityMessage = L"所持金の上限を超えるため売却できません。";
		SceneSound::Play(SceneSound::Rejected);
		return;
	}
	auto previous = data;
	data.MonsterMaterials -= count;
	data.Gold += count * MaterialPrice;
	CommitFacilityChange(std::move(previous), L"魔物素材を売却しました。");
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
	SceneSound::Play(SceneSound::QuestAccept);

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
	const int credited = (std::min)(reward, maxGold - gold);
	gold += credited;
	SAVE_MANAGER.Save();
	m_Diorama->QuestFeedback = L"依頼達成　+" + std::to_wstring(credited) + L" G";
	m_Diorama->QuestFeedbackSeconds = 2.5f;
	SceneSound::Play(SceneSound::QuestReport);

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
	if (m_UI->IsInnBackClicked())
	{
		ReturnToOverview();
		return;
	}
	if (GetFacilityAction() != 0)
		return;

	auto& data = SAVE_MANAGER.Data();
	if (data.Gold < InnPrice || data.Players.empty() || data.Day >= TownMaxValue)
	{
		m_Diorama->FacilityMessage = data.Gold < InnPrice ? L"宿泊には50 G必要です。" :
			(data.Players.empty() ? L"冒険から戻ると宿泊できます。" : L"日数が上限に達しました。");
		SceneSound::Play(SceneSound::Rejected);
		return;
	}

	auto previous = data;
	data.Gold -= InnPrice;
	++data.Day;
	for (auto& entry : data.Players)
	{
		entry.second.HP = entry.second.MaxHP;
		entry.second.MP = entry.second.MaxMP;
	}
	CommitFacilityChange(std::move(previous), L"翌朝になり、HPとMPが全回復しました。");
}

void TownScene::UpdateTavern()
{
	if (m_UI->IsTavernBackClicked())
		ReturnToOverview();
}

void TownScene::UpdateMarket()
{
	auto& town = *m_Diorama;
	if (m_UI->IsMarketBackClicked())
	{
		if (town.MarketStoreOpen)
		{
			town.MarketStoreOpen = false;
			town.FacilityMessage = L"";
		}
		else
			ReturnToOverview();
		return;
	}

	const int action = GetFacilityAction();
	if (action < 0)
		return;
	if (!town.MarketStoreOpen)
	{
		if (action == 0)
		{
			SceneSound::Play(SceneSound::UiClick);
			town.MarketStoreOpen = true;
		}
		return;
	}

	auto& data = SAVE_MANAGER.Data();
	auto previous = data;
	if (action == 0)
	{
		if (data.Gold < PotionBuyPrice || data.Potions >= TownMaxValue)
		{
			town.FacilityMessage = data.Gold < PotionBuyPrice ? L"所持金が足りません。" :
				L"所持数が上限に達しました。";
			SceneSound::Play(SceneSound::Rejected);
			return;
		}
		++data.Potions;
		data.Gold -= PotionBuyPrice;
		CommitFacilityChange(std::move(previous), L"回復薬を購入しました。");
	}
	else if (action == 1)
	{
		if (data.Potions == 0 || data.Gold > TownMaxValue - PotionSellPrice)
		{
			town.FacilityMessage = data.Potions == 0 ? L"売却できる回復薬がありません。" :
				L"所持金が上限に達しました。";
			SceneSound::Play(SceneSound::Rejected);
			return;
		}
		--data.Potions;
		data.Gold += PotionSellPrice;
		CommitFacilityChange(std::move(previous), L"回復薬を売却しました。");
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




bool TownScene::CommitFacilityChange(GameSaveData previous, const wchar_t* message)
{
	// 書き込み失敗時は、料金・在庫・回復をまとめて取り消す。
	if (!SAVE_MANAGER.Save())
	{
		SAVE_MANAGER.Data() = std::move(previous);
		m_Diorama->FacilityMessage = L"保存に失敗したため取引を取り消しました。";
		SceneSound::Play(SceneSound::Rejected);
		return false;
	}
	m_Diorama->FacilityMessage = message;
	SceneSound::Play(m_CurrentState == TownSceneState::Inn ? SceneSound::InnRest : SceneSound::Trade);
	return true;
}

int TownScene::GetFacilityAction() const
{
#ifdef _DEBUG
	if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse)
		return -1;
#endif
	if (!INPUT_MANAGER.IsMousePressed(MouseButton::Left))
		return -1;

	const auto mouse = INPUT_MANAGER.GetMousePosition();
	const auto position = FacilityPoint(440.0f, 395.0f);
	const auto size = FacilityPoint(184.0f, 44.0f);
	for (int i = 0; i < 2; ++i)
	{
		const auto button = position + FacilityPoint(214.0f * i, 0.0f);
		if (mouse.x >= button.x && mouse.x < button.x + size.x &&
			mouse.y >= button.y && mouse.y < button.y + size.y)
			return i;
	}
	return -1;
}

void TownScene::DrawFacilityContent(bool textPass)
{
	const auto& data = SAVE_MANAGER.Data();
	const auto& town = *m_Diorama;
	const wchar_t* title = nullptr;
	std::wstring description;
	const wchar_t* actions[2] = {};
	switch (m_CurrentState)
	{
	case TownSceneState::GuildInterior:
		m_UI->DrawGuildMarkers(town.Solid.Get(), textPass, town.Motion == TownDiorama::Phase::Ready);
		return;
	case TownSceneState::Reception:
		if (textPass && town.QuestFeedbackSeconds > 0.0f)
			FontRenderer::DrawText(town.QuestFeedback, 24.0f, Vector2(670.0f, 644.0f),
				Vector2(304.0f, 44.0f), Color(1.0f, 0.9f, 0.68f, 1.0f));
		return;
	case TownSceneState::Shop:
		title = L"魔物素材買取所";
		description = L"魔物素材 ×" + std::to_wstring(data.MonsterMaterials) +
			L"　単価 " + std::to_wstring(MaterialPrice) + L" G\nまとめて売却 " +
			std::to_wstring(static_cast<long long>(MaterialPrice) * data.MonsterMaterials) + L" G";
		actions[0] = L"1個売却";
		actions[1] = L"すべて売却";
		break;
	case TownSceneState::Inn:
		title = L"宿屋";
		description = L"一泊 " + std::to_wstring(InnPrice) + L" G\n翌朝まで休み、仲間全員のHPとMPを回復します。";
		actions[0] = L"泊まる";
		break;
	case TownSceneState::Market:
		title = town.MarketStoreOpen ? L"市場　道具屋" : L"市場";
		if (town.MarketStoreOpen)
		{
			description = L"回復薬 ×" + std::to_wstring(data.Potions) +
				L"\n購入 " + std::to_wstring(PotionBuyPrice) +
				L" G　売却 " + std::to_wstring(PotionSellPrice) + L" G";
			actions[0] = L"1個購入";
			actions[1] = L"1個売却";
		}
		else
		{
			description = L"利用する店を選んでください。";
			actions[0] = L"道具屋";
		}
		break;
	case TownSceneState::Tavern:
		title = L"酒場　旅人の噂";
		description = L"北の森で魔物の数が増えている。\n街道では商人が襲われたという話だ。\n古い遺跡で妙な光を見た者もいる。";
		break;
	case TownSceneState::Castle:
		title = L"王城　受付";
		description = L"ただいま謁見の予定はありません。";
		break;
	default:
		return;
	}

	if (!textPass && town.Solid)
	{
		SpriteRenderer::Draw(town.Solid.Get(), FacilityPoint(380, 150), FacilityPoint(520, 370),
			Color(0.06f, 0.08f, 0.12f, 0.94f));
		for (int i = 0; i < 2; ++i)
		{
			if (actions[i])
				SpriteRenderer::Draw(town.Solid.Get(), FacilityPoint(440 + 214.0f * i, 395),
					FacilityPoint(184, 44), Color(0.40f, 0.30f, 0.16f, 1.0f));
		}
	}
	if (!textPass)
		return;

	const Color textColor(1.0f, 0.92f, 0.74f, 1.0f);
	const float scale = FacilityPoint(0, 1).y;
	FontRenderer::DrawText(title, 28.0f * scale, FacilityPoint(420, 180),
		FacilityPoint(440, 42), textColor);
	FontRenderer::DrawText(description, 20.0f * scale, FacilityPoint(420, 246),
		FacilityPoint(450, 125), textColor);
	for (int i = 0; i < 2; ++i)
	{
		if (actions[i])
			FontRenderer::DrawText(actions[i], 19.0f * scale, FacilityPoint(456 + 214.0f * i, 404),
				FacilityPoint(165, 31), textColor);
	}
	if (*town.FacilityMessage)
		FontRenderer::DrawText(town.FacilityMessage, 17.0f * scale, FacilityPoint(420, 461),
			FacilityPoint(460, 42), textColor);
}




