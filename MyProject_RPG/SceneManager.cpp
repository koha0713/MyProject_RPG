#include "SceneManager.h"
#include "SceneClassFactory.h"
#include "LoadingScene.h"

#include <utility>

//==============================
// ライフサイクル
//==============================
void SceneManager::Initialize()
{

}

/**
 * @brief 終了処理：登録されているシーンを全て破棄
 */
void SceneManager::Finalize()
{
	// 登録されている全てのシーンの終了処理
	for (auto& s : m_scenes)
	{
		s.second->Finalize();
	}

	m_scenes.clear();
	m_currentSceneName.clear();

}

void SceneManager::Update(uint64_t delta)
{
	// 現在のシーンを更新
	m_scenes[m_currentSceneName]->Update(delta);

}

void SceneManager::Draw(uint64_t delta)
{
	// 現在のシーンを描画
	m_scenes[m_currentSceneName]->Draw(delta);

}

std::unique_ptr<IScene> SceneManager::TakeCurrentScene()
{
	auto it = m_scenes.find(m_currentSceneName);
	if (it == m_scenes.end())
		return nullptr;

	auto scene = std::move(it->second);
	m_scenes.erase(it);
	return scene;
}

void SceneManager::SetCurrentScene(std::string name)
{
	auto scene = SceneClassFactory::GetInstance().Create(name);
	if (!scene)
		return;

	if (auto previous = TakeCurrentScene())
		previous->Finalize();
	m_currentSceneName = name;
	scene->Initialize();
	ActivateScene(std::move(name), std::move(scene));
}

void SceneManager::LoadScene(std::string destination, bool fadePrevious)
{
	auto previous = TakeCurrentScene();
	if (!fadePrevious && previous)
	{
		previous->Finalize();
		previous.reset();
	}

	auto loading = std::make_unique<LoadingScene>(std::move(destination), std::move(previous));
	loading->Initialize();
	ActivateScene("LoadingScene", std::move(loading));
}

void SceneManager::ActivateScene(std::string name, std::unique_ptr<IScene> scene)
{
	if (auto previous = TakeCurrentScene())
		previous->Finalize();

	m_currentSceneName = std::move(name);
	auto* active = scene.get();
	m_scenes[m_currentSceneName] = std::move(scene);
	active->OnActivated();
}
