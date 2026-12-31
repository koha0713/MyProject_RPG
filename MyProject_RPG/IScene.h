#pragma once
#include <atomic>
#include <cstdint>
#include "SceneLoadTask.h"

/**
 * @class IScene
 * @brief シーンインターフェース
 */
class IScene {
public:
	IScene() = default;
	virtual ~IScene() = default;
	virtual void Initialize() = 0;
	// ワーカーから呼ぶ。リソース取得以外のScene状態・描画Contextには触れない。
	virtual void PreloadAssets(const std::atomic_bool&, ScenePreloadProgress&) const {}
	virtual SceneLoadTask InitializeInSteps()
	{
		Initialize();
		co_return;
	}
	// 初期化済みSceneが操作可能になった時点で呼ぶ。
	virtual void OnActivated() {}
	virtual void Finalize() = 0;
	virtual void Update(uint64_t delta) = 0;
	virtual void Draw(uint64_t delta) = 0;
};

