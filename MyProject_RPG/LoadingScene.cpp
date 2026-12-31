#include "LoadingScene.h"
#include "SceneSound.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <iterator>
#include <utility>

#include "FontRenderer.h"
#include "InputManager.h"
#include "Renderer.h"
#include "ResourceManager.h"
#include "SceneClassFactory.h"
#include "SceneManager.h"
#include "SpriteRenderer.h"
#include "Window.h"

namespace
{
    constexpr float TipIntervalSeconds = 3.0f;
    constexpr float LoadingVolume = 0.16f;
    constexpr const wchar_t* Tips[] = {
        L"TIPS: 宿屋に泊まるとHPとMPが回復する。",
        L"TIPS: 討伐で得た素材はギルドで売却できる。",
        L"TIPS: 市場の道具屋で回復薬を売買できる。",
        L"TIPS: 依頼を達成したらギルドの報告所へ。",
        L"TIPS: 施設の前で同じアイコンを押すと入れる。",
        L"TIPS: APを残したままでもターンを終了できる。",
    };

    std::size_t PickTip(std::size_t previous = std::size(Tips))
    {
        static std::mt19937 random(std::random_device{}());
        if (previous >= std::size(Tips))
            return std::uniform_int_distribution<std::size_t>(0, std::size(Tips) - 1)(random);

        // 前と同じ文章を候補から除き、切り替わりが分かるようにする。
        const auto index = std::uniform_int_distribution<std::size_t>(0, std::size(Tips) - 2)(random);
        return index < previous ? index : index + 1;
    }

    constexpr float FadeInSeconds = 0.22f;
    constexpr float FadeOutSeconds = 0.25f;
    constexpr float MinimumAnimatedSeconds = 0.55f;
    constexpr float WalkFrameSeconds = 0.14f;
    constexpr int WalkFrameCount = 6;
    constexpr int MuleFrameCount = 5;
    constexpr int BarSegmentCount = 30;
    constexpr float PreloadBarShare = 0.75f;
}

LoadingScene::LoadingScene(std::string destination, std::unique_ptr<IScene> previous)
    : m_Destination(std::move(destination)), m_Previous(std::move(previous)),
      m_State(m_Previous ? State::LeavingPrevious : State::FadeIn)
{
}

void LoadingScene::Initialize()
{
    m_TipIndex = PickTip();
    if (!m_Previous)
        m_LoadingSound = SceneSound::Play(SceneSound::LoadingLoop, LoadingVolume, true);
    m_Background = RESOURCE_MANAGER.LoadTexture("Assets/Textures/Loading/Loading_Common.png");
    m_Party = RESOURCE_MANAGER.LoadTexture("Assets/Textures/Loading/LoadingParty.png");
    if (m_Party && (m_Party->GetWidth() == 0 || m_Party->GetHeight() == 0 ||
        m_Party->GetWidth() % WalkFrameCount != 0 || m_Party->GetHeight() % 2 != 0))
        m_Party.reset();

    // 既存のSpriteRendererで暗転を描くための共有色ピクセル。
    const uint32_t white = 0xffffffffu;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = desc.Height = desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{};
    data.pSysMem = &white;
    data.SysMemPitch = sizeof(white);
    auto* device = Renderer::GetDevice();
    ComPtr<ID3D11Texture2D> texture;
    if (device && SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())))
        device->CreateShaderResourceView(texture.Get(), nullptr, m_Solid.GetAddressOf());
}

void LoadingScene::Finalize()
{
    if (m_LoadingSound.IsValid())
        SOUND_MANAGER.Stop(m_LoadingSound);
    // 終了時もSceneやD3D Deviceを破棄する前に先読みの完了を待つ。
    m_StopPreload.store(true);
    if (m_Preload.valid())
        m_Preload.wait();
    m_InitSteps = {};
    if (m_Previous)
        m_Previous->Finalize();
    if (m_Next && m_InitStarted)
        m_Next->Finalize();
    m_Previous.reset();
    m_Next.reset();
}

void LoadingScene::Update(uint64_t delta)
{
    // 重い初期化ステップで発生した大きなdeltaを、アニメーションやFadeへ持ち込まない。
    const float seconds = (std::min)(static_cast<float>(delta) / 1'000'000.0f, 0.05f);
    m_StateTime += seconds;
    if (m_State != State::LeavingPrevious)
    {
        m_AnimationTime += seconds;
        m_TipTime += static_cast<float>(delta) / 1'000'000.0f;
        if (m_TipTime >= TipIntervalSeconds)
        {
            m_TipTime = std::fmod(m_TipTime, TipIntervalSeconds);
            m_TipIndex = PickTip(m_TipIndex);
        }
    }

    switch (m_State)
    {
    case State::LeavingPrevious:
        if (m_OpaqueFrameDrawn)
        {
            m_Previous->Finalize();
            m_Previous.reset();
            // 出発元の音が終わってから環境音を開始する。
            m_LoadingSound = SceneSound::Play(SceneSound::LoadingLoop, LoadingVolume, true);
            m_State = State::FadeIn;
            m_StateTime = 0.0f;
            m_OpaqueFrameDrawn = false;
        }
        break;
    case State::FadeIn:
        if (m_StateTime >= FadeInSeconds)
        {
            m_State = State::Loading;
            m_StateTime = 0.0f;
        }
        break;
    case State::Loading:
        if (!m_LoadingFrameDrawn)
            break;
        try
        {
            if (!m_Next)
            {
                m_Next = SceneClassFactory::GetInstance().Create(m_Destination);
                if (!m_Next)
                {
                    m_State = State::Failed;
                    break;
                }

                // ワーカーは先読みだけ担当する。Scene::InitializeとDrawはメイン側。
                m_Preload = std::async(std::launch::async, [this]()
                {
                    m_Next->PreloadAssets(m_StopPreload, m_PreloadProgress);
                });
                break;
            }

            if (m_Preload.valid())
            {
                if (m_Preload.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                    break;
                m_Preload.get();
                m_PreloadComplete = true;
            }
            if (!m_InitStarted)
            {
                m_InitSteps = m_Next->InitializeInSteps();
                m_InitStarted = true;
            }

            // このフレームの残りで必ずLoadingSceneの描画へ戻る。
            if (!m_InitComplete)
                m_InitComplete = m_InitSteps.Advance();
            if (m_InitComplete && m_AnimationTime >= MinimumAnimatedSeconds)
            {
                m_InitSteps = {};
                SceneSound::Play(SceneSound::LoadingComplete, 0.45f);
                m_State = State::FadeOut;
                m_StateTime = 0.0f;
            }
        }
        catch (...)
        {
            m_State = State::Failed;
        }
        break;
    case State::FadeOut:
        if (m_LoadingSound.IsValid())
            SOUND_MANAGER.SetVolume(m_LoadingSound,
                LoadingVolume * (std::max)(0.0f, 1.0f - m_StateTime / FadeOutSeconds));
        if (m_OpaqueFrameDrawn)
        {
            // ActivateSceneがこのLoadingSceneを破棄する。以後メンバーへアクセスしない。
            SceneManager::ActivateScene(std::move(m_Destination), std::move(m_Next));
            return;
        }
        break;
    case State::Failed:
        if (INPUT_MANAGER.IsKeyPressed(KeyCode::Escape))
        {
            SceneManager::SetCurrentScene("TitleScene");
            return;
        }
        break;
    }
}

void LoadingScene::DrawFade(float opacity)
{
    SpriteRenderer::Begin();
    SpriteRenderer::Draw(m_Solid.Get(), Vector2(0.0f, 0.0f),
        Vector2(static_cast<float>(Window::GetWidth()), static_cast<float>(Window::GetHeight())),
        Color(0.0f, 0.0f, 0.0f, (std::min)(opacity, 1.0f)));
    SpriteRenderer::End();
}

void LoadingScene::Draw(uint64_t delta)
{
    if (m_State == State::LeavingPrevious)
    {
        m_Previous->Draw(delta);
        DrawFade(m_StateTime / FadeOutSeconds);
        m_OpaqueFrameDrawn = m_StateTime >= FadeOutSeconds;
        return;
    }

    const float width = static_cast<float>(Window::GetWidth());
    const float height = static_cast<float>(Window::GetHeight());
    if (width <= 0.0f || height <= 0.0f)
        return;

    const float scale = (std::min)(width / 1280.0f, height / 720.0f);
    const Vector2 origin((width - 1280.0f * scale) * 0.5f, (height - 720.0f * scale) * 0.5f);
    const auto at = [&](float x, float y)
    {
        return Vector2(origin.x + x * scale, origin.y + y * scale);
    };
    const Color white(1, 1, 1, 1);
    const Color ink(0.31f, 0.27f, 0.20f, 1.0f);
    SpriteRenderer::Begin();
    SpriteRenderer::Draw(m_Solid.Get(), Vector2(0, 0), Vector2(width, height),
        Color(0.94f, 0.91f, 0.82f, 1.0f));
    if (m_Background)
        SpriteRenderer::Draw(m_Background->GetShaderResourceView(), origin,
            Vector2(1280.0f * scale, 720.0f * scale), white);

    if (m_Party)
    {
        // 同じシートの上段6コマが冒険者、下段5コマがロバ。足元を基準に配置。
        const float sheetWidth = static_cast<float>(m_Party->GetWidth());
        const float sheetHeight = static_cast<float>(m_Party->GetHeight());
        const float cellWidth = sheetWidth / WalkFrameCount;
        const float cellHeight = sheetHeight * 0.5f;
        const auto drawWalker = [&](int row, int frameCount, float centerX)
        {
            const int frame = static_cast<int>(std::fmod(
                m_AnimationTime / WalkFrameSeconds, static_cast<float>(frameCount)));
            SpriteRenderer::Draw(m_Party->GetShaderResourceView(),
                at(centerX - cellWidth * 0.5f, 436.0f - cellHeight),
                Vector2(cellWidth * scale, cellHeight * scale), white,
                Vector2((frame * cellWidth + 0.5f) / sheetWidth, (row * cellHeight + 0.5f) / sheetHeight),
                Vector2(((frame + 1) * cellWidth - 0.5f) / sheetWidth,
                    ((row + 1) * cellHeight - 0.5f) / sheetHeight));
        };
        drawWalker(1, MuleFrameCount, 526.0f);
        drawWalker(0, WalkFrameCount, 640.0f);
    }

    if (m_State != State::Failed)
    {
        // 完了件数と明示的な初期化チェックポイントのみを使用する。
        const auto completed = m_PreloadProgress.Completed.load();
        const auto total = m_PreloadProgress.Total.load();
        const float assets = m_PreloadComplete ? 1.0f :
            (total ? (std::min)(1.0f, static_cast<float>(completed) / total) : 0.0f);
        const float init = m_InitComplete ? 1.0f : m_InitSteps.Progress();
        const float progress = assets * PreloadBarShare + init * (1.0f - PreloadBarShare);
        // 枠の中を30区画で描く。最後の区画の幅にも実進捗を反映する。
        constexpr float segmentPitch = 13.4f;
        for (int i = 0; i < BarSegmentCount; ++i)
        {
            const float filled = (std::max)(0.0f, (std::min)(1.0f, progress * BarSegmentCount - i));
            if (filled <= 0.0f)
                break;
            const float t = static_cast<float>(i) / (BarSegmentCount - 1);
            SpriteRenderer::Draw(m_Solid.Get(), at(440.0f + i * segmentPitch, 600.0f),
                Vector2(10.5f * scale * filled, 15.0f * scale),
                Color(0.43f + 0.34f * t, 0.53f + 0.13f * t, 0.28f + 0.07f * t, 1.0f));
        }
    }
    SpriteRenderer::End();

    FontRenderer::Begin();
    if (!m_Background)
        FontRenderer::DrawText(L"LOADING...", 24.0f * scale,
            at(565.0f, 552.0f), Vector2(200.0f * scale, 38.0f * scale), ink);
    const wchar_t* tip = m_State == State::Failed ? L"移動できませんでした。Escで戻る" :
        Tips[m_TipIndex];
    FontRenderer::DrawText(tip, 17.0f * scale,
        at(482.0f, 631.0f), Vector2(400.0f * scale, 28.0f * scale), ink);
    FontRenderer::End();

    if (m_State == State::FadeIn)
        DrawFade((std::max)(0.0f, 1.0f - m_StateTime / FadeInSeconds));
    else if (m_State == State::Loading)
        m_LoadingFrameDrawn = true;
    else if (m_State == State::FadeOut)
    {
        DrawFade(m_StateTime / FadeOutSeconds);
        m_OpaqueFrameDrawn = m_StateTime >= FadeOutSeconds;
    }
}

