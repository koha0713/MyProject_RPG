#include "CharacterPortraitComponent.h"

#include <algorithm>
#include <utility>
#include <Windows.h>

#include "ResourceManager.h"
#include "SpriteRenderer.h"
#include "Texture.h"
#include "Window.h"
#include "DebugUI.h"

namespace
{
    void LogPortraitError(const char* reason, const std::string& path)
    {
        const std::string message = std::string("[CharacterPortrait] ") + reason + ": " + path + "\n";
        OutputDebugStringA(message.c_str());
    }
}

CharacterPortraitComponent::CharacterPortraitComponent(const CharacterPortraitDesc& desc)
    : m_Desc(desc)
{
    if (m_Desc.SpriteCount <= 0)
    {
        LogPortraitError("invalid sprite count, using 1", m_Desc.TexturePath);
        m_Desc.SpriteCount = 1;
    }
    if (m_Desc.DefaultSpriteIndex < 0 || m_Desc.DefaultSpriteIndex >= GetSpriteCount())
        m_Desc.DefaultSpriteIndex = 0;

    ResetExpression();
    SetAlpha(m_Desc.Alpha);
}

void CharacterPortraitComponent::Finalize()
{
    m_Texture.reset();
    m_LoadAttempted = false;
}

void CharacterPortraitComponent::SetSpriteIndex(int index)
{
    if (index >= 0 && index < GetSpriteCount())
        m_SpriteIndex = index;
}

void CharacterPortraitComponent::SetAlpha(float alpha)
{
    m_Desc.Alpha = (std::max)(0.0f, (std::min)(alpha, 1.0f));
}

void CharacterPortraitComponent::LoadTexture()
{
    // 初回表示でのみ取得し、未訪問の施設のPNGは読み込まない。
    m_LoadAttempted = true;
    auto texture = RESOURCE_MANAGER.LoadTexture(m_Desc.TexturePath);
    if (!texture || !texture->IsValid())
    {
        LogPortraitError("texture load failed", m_Desc.TexturePath);
        return;
    }

    if (texture->GetHeight() == 0 || texture->GetWidth() == 0 ||
        texture->GetWidth() % GetSpriteCount() != 0)
    {
        LogPortraitError("invalid horizontal sprite sheet dimensions", m_Desc.TexturePath);
        return;
    }

    m_Texture = std::move(texture);
}

void CharacterPortraitComponent::Draw()
{
    if (!IsVisible() || m_Desc.Alpha <= 0.0f ||
        m_Desc.Size.x <= 0.0f || m_Desc.Size.y <= 0.0f)
        return;

    if (!m_LoadAttempted)
        LoadTexture();
    if (!m_Texture)
        return;

    const auto frameWidth = m_Texture->GetWidth() / GetSpriteCount();
    const auto frameHeight = m_Texture->GetHeight();
    const float fit = (std::min)(m_Desc.Size.x / frameWidth, m_Desc.Size.y / frameHeight);
    Vector2 size(frameWidth * fit, frameHeight * fit);
    Vector2 position = m_Desc.Position;

    if (m_Desc.ScaleWithViewport)
    {
        const float sx = static_cast<float>(Window::GetWidth()) / 1280.0f;
        const float sy = static_cast<float>(Window::GetHeight()) / 720.0f;
        position = Vector2(position.x * sx, position.y * sy);
        size *= (std::min)(sx, sy);
    }

    if (m_Desc.Anchor == PortraitAnchor::BottomCenter)
        position -= Vector2(size.x * 0.5f, size.y);

    // 半テクセル内側を使い、線形サンプラーが隣の表情を混ぜないようにする。
    const float texWidth = static_cast<float>(m_Texture->GetWidth());
    const float frameLeft = static_cast<float>(frameWidth * GetSpriteIndex());
    const float inset = HasExpressionVariants() ? 0.5f : 0.0f;
    SpriteRenderer::Draw(m_Texture->GetShaderResourceView(), position, size,
        Color(1.0f, 1.0f, 1.0f, m_Desc.Alpha),
        Vector2((frameLeft + inset) / texWidth, 0.0f),
        Vector2((frameLeft + frameWidth - inset) / texWidth, 1.0f));
}


void CharacterPortraitComponent::DrawDebugUI()
{
    //=====================================
    // Position
    //=====================================

    if (ImGui::DragFloat2(
        "Position",
        &m_Desc.Position.x,
        1.0f))
    {
        SetPosition(
            m_Desc.Position);
    }

    //=====================================
    // Size
    //=====================================
    if (ImGui::DragFloat2(
        "Size",
        &m_Desc.Size.x,
        1.0f,
        1.0f,
        2000.0f))
    {
        SetSize(
            m_Desc.Size);
    }
}