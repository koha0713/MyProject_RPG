#pragma once

#include <cstddef>
#include <future>
#include <memory>
#include <string>

#include "IScene.h"
#include "Texture.h"
#include "SoundHandle.h"

// 遷移先のロジックは既存Sceneに委譲する。描画・先読み・段階初期化の順序だけを管理する。
class LoadingScene final : public IScene
{
public:
    LoadingScene(std::string destination, std::unique_ptr<IScene> previous);
    void Initialize() override;
    void Finalize() override;
    void Update(uint64_t delta) override;
    void Draw(uint64_t delta) override;

private:
    enum class State { LeavingPrevious, FadeIn, Loading, FadeOut, Failed };
    void DrawFade(float opacity);

    std::string m_Destination;
    std::unique_ptr<IScene> m_Previous;
    std::unique_ptr<IScene> m_Next;
    std::atomic_bool m_StopPreload{false};
    std::future<void> m_Preload;
    ScenePreloadProgress m_PreloadProgress;
    bool m_PreloadComplete = false;
    bool m_InitComplete = false;
    SceneLoadTask m_InitSteps;
    bool m_InitStarted = false;
    std::shared_ptr<Texture> m_Background;
    std::shared_ptr<Texture> m_Party;
    ComPtr<ID3D11ShaderResourceView> m_Solid;
    State m_State = State::FadeIn;
    float m_StateTime = 0.0f;
    float m_AnimationTime = 0.0f;
    SoundHandle m_LoadingSound{};
    float m_TipTime = 0.0f;
    std::size_t m_TipIndex = 0;
    bool m_OpaqueFrameDrawn = false;
    bool m_LoadingFrameDrawn = false;
};

