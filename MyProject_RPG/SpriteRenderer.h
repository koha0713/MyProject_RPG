#pragma once

/**
 * @file SpriteRenderer.h
 * @brief DirectX11によるScreen空間Sprite描画
 */

#include <d3d11.h>

#include "CommonType.h"
#include "NonCopyable.h"

 /**
  * @brief Screen空間の2D画像描画
  */
class SpriteRenderer :
	private NonCopyable
{
public:

	//====================
	// Lifecycle
	//====================

	static bool Initialize();

	static void Finalize();

	//====================
	// Frame
	//====================

	/**
	 * @brief UI描画開始
	 */
	static void Begin();

	/**
	 * @brief UI描画終了
	 */
	static void End();

	//====================
	// Draw
	//====================

	/**
	 * @brief TextureをScreen座標へ描画
	 *
	 * @param texture 描画Texture
	 * @param position 左上座標
	 * @param size 描画サイズ
	 * @param color 乗算Color
	 */
	static void Draw(
		ID3D11ShaderResourceView* texture,
		const Vector2& position,
		const Vector2& size,
		const Color& color);

	// UVの矩形を指定する。従来のDrawはTexture全体を描画する。
	static void Draw(
		ID3D11ShaderResourceView* texture,
		const Vector2& position,
		const Vector2& size,
		const Color& color,
		const Vector2& uvMin,
		const Vector2& uvMax);

private:

	static bool CreatePipeline();

private:

	static ComPtr<ID3D11VertexShader>
		m_VertexShader;

	static ComPtr<ID3D11PixelShader>
		m_PixelShader;

	static ComPtr<ID3D11InputLayout>
		m_InputLayout;

	static ComPtr<ID3D11Buffer>
		m_VertexBuffer;

	static ComPtr<ID3D11SamplerState>
		m_SamplerState;

	static bool
		m_IsDrawing;
};
