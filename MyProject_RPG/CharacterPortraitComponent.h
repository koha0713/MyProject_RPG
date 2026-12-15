#pragma once

#include <memory>
#include <string>

#include "CommonType.h"
#include "Component.h"

class Texture;

enum class PortraitAnchor
{
    TopLeft,
    BottomCenter
};

enum class PortraitExpression
{
    Normal = 0,
    Smile,
    Troubled,
    Surprised,
    Serious
};

struct CharacterPortraitDesc
{
    std::string TexturePath;
    int SpriteCount = 1;
    int DefaultSpriteIndex = 0;
    Vector2 Position{ 0.0f, 0.0f };
    Vector2 Size{ 500.0f, 650.0f };
    PortraitAnchor Anchor = PortraitAnchor::TopLeft;
    bool Visible = true;
    float Alpha = 1.0f;
    // Townなど画面サイズが変わるUIでは1280×720を基準にする。
    bool ScaleWithViewport = false;
};

class CharacterPortraitComponent : public Component
{
public:
    explicit CharacterPortraitComponent(const CharacterPortraitDesc& desc);

    void Finalize() override;
    void Draw() override;
    const char* GetComponentName() const override { return "CharacterPortraitComponent"; }

    void SetSpriteIndex(int index);
    int GetSpriteIndex() const { return m_SpriteIndex; }
    int GetSpriteCount() const { return m_Desc.SpriteCount; }
    bool HasExpressionVariants() const { return GetSpriteCount() > 1; }
    void SetExpression(PortraitExpression expression) { SetSpriteIndex(static_cast<int>(expression)); }
    void ResetExpression() { m_SpriteIndex = m_Desc.DefaultSpriteIndex; }

    void SetVisible(bool visible) { m_Desc.Visible = visible; }
    bool IsVisible() const { return m_Desc.Visible; }
    void SetPosition(const Vector2& position) { m_Desc.Position = position; }
    void SetSize(const Vector2& size) { m_Desc.Size = size; }
    void SetAlpha(float alpha);

    void DrawDebugUI() override;

private:
    void LoadTexture();

    CharacterPortraitDesc m_Desc;
    std::shared_ptr<Texture> m_Texture;
    int m_SpriteIndex = 0;
    bool m_LoadAttempted = false;
};
