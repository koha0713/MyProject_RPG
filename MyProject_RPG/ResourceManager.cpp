#include "ResourceManager.h"
#include "ModelLoader.h"
#include "Renderer.h"
#include "SceneLoadTask.h"
#include <filesystem>
#include <utility>

//=================================================
// ライフサイクル
//=================================================
void ResourceManager::Initialize()
{
	// 初期化処理は特に必要なし
}

void ResourceManager::Finalize()
{
	// ModelDataがTextureへのshared_ptrを
	// 保持しているためModelから先に解放する
	ClearModels();

	// Textureキャッシュ解放
	ClearTextures();
}

//=================================================
// ModelData関係
//=================================================
std::shared_ptr<ModelData> ResourceManager::LoadModel(
	const std::string& filePath)
{
	// 既に読み込まれている場合は、既存のリソースを返す
	{
		const std::lock_guard lock(m_CacheMutex);
		const auto it = m_ModelDataMap.find(filePath);
		if (it != m_ModelDataMap.end())
			return it->second;
	}

	// モデルデータを読み込む(新規の場合)
	auto modelData =
		ModelLoader::LoadModel(
			filePath,
			1.0f,
			true,
			false);

	if (!modelData)
	{
		// Assimp読み込み失敗
		return nullptr;
	}

	//====================
	// GPU Mesh生成
	//====================

	if (!modelData->CreateGpuResources(
		Renderer::GetDevice()))
	{
		return nullptr;
	}

	//====================
	// Material Texture生成
	//====================
	for (auto& material :
		modelData->GetMaterials())
	{
		// Texture指定がないMaterialは
		// DiffuseColorだけで描画する
		if (material.TexturePath.empty())
		{
			continue;
		}

		auto texture =
			LoadTexture(
				material.TexturePath);

		if (!texture)
		{
			// Textureだけ読み込めなくても
			// モデル全体のロード失敗にはしない。
			//
			// Renderer側でDiffuseColorへ
			// フォールバックする。
			continue;
		}

		material.Texture =
			std::move(texture);
	}

	// 読み込んだモデルデータをマップに登録
	// キャッシュの操作だけ保護し、I/OやGPUリソース生成中にロックしない。
	const std::lock_guard lock(m_CacheMutex);
	return m_ModelDataMap.emplace(filePath, std::move(modelData)).first->second;
}

void ResourceManager::UnloadModel(
	const std::string& filePath)
{
	// モデルデータをマップから削除
	const std::lock_guard lock(m_CacheMutex);
	m_ModelDataMap.erase(filePath);
}

void ResourceManager::ClearModels()
{
	// モデルデータを全て解放
	const std::lock_guard lock(m_CacheMutex);
	m_ModelDataMap.clear();
}

//=================================================
// Texture関係
//=================================================
std::shared_ptr<Texture>
ResourceManager::LoadTexture(
	const std::string& filePath)
{
	if (filePath.empty())
	{
		return nullptr;
	}

	//====================
	// パス正規化
	//====================

	const std::string normalizedPath =
		std::filesystem::path(filePath)
		.lexically_normal()
		.string();

	//====================
	// キャッシュ確認
	//====================

	{
		const std::lock_guard lock(m_CacheMutex);
		const auto it = m_TextureMap.find(normalizedPath);
		if (it != m_TextureMap.end())
			return it->second;
	}

	//====================
	// 新規Texture生成
	//====================

	auto texture =
		std::make_shared<Texture>();

	if (!texture->Load(
		Renderer::GetDevice(),
		normalizedPath))
	{
		return nullptr;
	}

	//====================
	// キャッシュ登録
	//====================

	const std::lock_guard lock(m_CacheMutex);
	return m_TextureMap.emplace(normalizedPath, std::move(texture)).first->second;
}

void ResourceManager::UnloadTexture(
	const std::string& filePath)
{
	const std::string normalizedPath =
		std::filesystem::path(filePath)
		.lexically_normal()
		.string();

	const std::lock_guard lock(m_CacheMutex);
	m_TextureMap.erase(
		normalizedPath);
}

void ResourceManager::ClearTextures()
{
	const std::lock_guard lock(m_CacheMutex);
	m_TextureMap.clear();
}

void ResourceManager::Preload(const std::set<std::string>& models,
	const std::set<std::string>& textures, const std::atomic_bool& stop,
	ScenePreloadProgress& progress)
{
	progress.Total.store(models.size() + textures.size());
	for (const auto& path : models)
	{
		if (stop.load())
			return;
		LoadModel(path);
		// キャッシュヒットやフォールバック対象も、処理済みとして一度だけ数える。
		progress.Completed.fetch_add(1);
	}
	for (const auto& path : textures)
	{
		if (stop.load())
			return;
		LoadTexture(path);
		progress.Completed.fetch_add(1);
	}
}
