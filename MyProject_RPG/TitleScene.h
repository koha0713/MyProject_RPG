#pragma once

#include "SaveManager.h"
#include <array>
#include <random>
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
    Vector3 RoadPosition(float row) const;
    void UpdatePartyPositions();
    void ResetJourney();
    void BeginEncounter();
    void UpdateEncounter(float seconds);
    bool CreateDistantScenery();

    // メニューの入力領域と描画。
    GameObject* CreateButton(const char* name);
    void LayoutButtons();
    void DrawMenu(float opacity);

    // 装飾・タイトル文字・サブタイトルを生成し、描画前に座標を更新する。
    void CreateTitleLogo();
    void UpdateTitleLogoLayout(float opacity);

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

    // タイトル専用の横追従ビューと、シャドウの中心。
    Matrix4x4 m_TitleView{};
    Vector3 m_TitleShadowFocus{};

    TerrainRendererComponent* m_Terrain = nullptr;
    // ワールド演出とメニューの状態は独立させる。
    enum class JourneyPhase
    {
        Walking,
        Encounter,
        FadeOut,
        FadeIn
    };

    std::array<GameObject*, 3> m_Party{};
    GameObject* m_Enemy = nullptr;
    TransformComponent* m_Tree = nullptr;
    JourneyPhase m_JourneyPhase = JourneyPhase::Walking;
    float m_LeadRow = 0.0f;
    float m_EncounterRow = 0.0f;
    float m_EncounterTime = 0.0f;
    float m_WorldFade = 0.0f;
    bool m_EncounterPlayed = false;
    Vector3 m_EnemyStart{};
    Vector3 m_EnemyStop{};
    std::mt19937 m_Random{ std::random_device{}() };

    // 1280×720基準。各文字の位置はタイトル全体の原点からの相対座標。
    inline static constexpr wchar_t LogoTitle[] = L"グリッド・アドベンチャー";
    inline static constexpr auto LogoLetterCount =
        sizeof(LogoTitle) / sizeof(LogoTitle[0]) - 1;

    struct LogoLetterLayout
    {
        float X = 0.0f;
        float Y = 0.0f;
        float Size = 36.0f;
    };

    GameObject* m_TitleLogoDecoration = nullptr;
    GameObject* m_TitleSubtitle = nullptr;
    std::array<GameObject*, LogoLetterCount> m_TitleLetters{};
    std::array<LogoLetterLayout, LogoLetterCount> m_TitleLetterLayout{};

    Vector2 m_LogoDecorationPosition{ 45.0f, 28.5f };
    Vector2 m_LogoDecorationSize{ 480.0f, 230.0f };
    Vector2 m_LogoTitlePosition{ 85.0f, 140.0f };
    Vector2 m_LogoSubtitlePosition{ 90.0f, 245.0f };
    float m_LogoSubtitleSize = 19.0f;

    // 振幅は基準画面上のpx。速度は1秒あたりのラジアン。
    float m_LogoBobAmplitude = 1.8f;
    float m_LogoBobSpeed = 2.0f;
    float m_LogoBobPhaseStep = 0.32f;

    GameObject* m_StartButton = nullptr;
    GameObject* m_ContinueButton = nullptr;
    enum class SaveSlotMode { Closed, NewGame, Continue };
    void OpenSaveSlots(SaveSlotMode mode);
    void UpdateSaveSlots();
    void DrawSaveSlots();
    SaveSlotMode m_SaveSlotMode = SaveSlotMode::Closed;
    std::array<SaveSlotInfo, SaveManager::SlotCount> m_SaveSlots{};
    int m_OverwriteSlot = 0;
    bool m_LoadFailed = false;
    GameObject* m_ExitButton = nullptr;
    GameObject* m_HoveredButton = nullptr;

    AudioSourceComponent* m_Bgm = nullptr;


    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_SolidTexture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_LeftGradient;
    // タイトル用の夕空。
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_SkyGradient;

    // 奥から順に、遠い山・丘と城・手前の木立。
    std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>, 3>
        m_DistantSceneryLayers;

    TitleSceneState m_State = TitleSceneState::Idle;
    float m_WorldTime = 0.0f;
    float m_TransitionTime = 0.0f;
};

REGISTER_CLASS(TitleScene)


