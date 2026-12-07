#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include "IScene.h"
#include "SceneClassFactory.h"
#include "GameObjectManager.h"
#include "GridMap.h"
#include "TerrainMapData.h"
#include "VisibilityTexture.h"

class AudioSourceComponent;
class CameraComponent;
class CharacterAnimationComponent;
class EnemyAIComponent;
class TerrainRendererComponent;
class TransformComponent;

enum class TitleSceneState
{
    Idle,
    Starting,
    Exiting
};

class TitleScene : public IScene
{
public:
    void Initialize() override;
    void Finalize() override;
    void Update(uint64_t delta) override;
    void Draw(uint64_t delta) override;

private:
    // 背景の生成と更新。
    void CreateWorld();
    GameObject* CreateModel(
        const char* name,
        const char* modelPath,
        const char* texturePath,
        const Vector3& position,
        float scale);
    void UpdateWorld(float seconds);
    void UpdateCamera();

    // メニューの入力領域と描画。
    GameObject* CreateButton(const char* name);
    void LayoutButtons();
    void DrawMenu(float opacity);
    bool CreateUITextures();
    void CreateAudio();

    // 暗転開始後はボタン入力を停止する。
    void BeginTransition(TitleSceneState state);

private:
    GridMap m_Grid;
    TerrainMapData m_TerrainData;
    VisibilityMap m_VisibleMap;
    VisibilityTexture m_VisibleTexture;
    GameObjectManager m_Objects;

    CameraComponent* m_Camera = nullptr;
    TerrainRendererComponent* m_Terrain = nullptr;
    EnemyAIComponent* m_EnemyAI = nullptr;
    TransformComponent* m_NpcTransform = nullptr;
    CharacterAnimationComponent* m_NpcAnimation = nullptr;

    GameObject* m_StartButton = nullptr;
    GameObject* m_ExitButton = nullptr;
    GameObject* m_HoveredButton = nullptr;

    AudioSourceComponent* m_Bgm = nullptr;
    AudioSourceComponent* m_MenuSound = nullptr;

    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_SolidTexture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_LeftGradient;
    // タイトル用の夕空。
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_SkyGradient;

    TitleSceneState m_State = TitleSceneState::Idle;
    float m_WorldTime = 0.0f;
    float m_TransitionTime = 0.0f;
    float m_EnemyWait = 0.0f;
    bool m_EnemyHasActed = false;
};

REGISTER_CLASS(TitleScene)