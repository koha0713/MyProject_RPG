#pragma once

#include <vector>

#include "Quest.h"
#include "NonCopyable.h"

/**
 * @brief 複数Questを管理するManager
 *
 * @details
 * Sceneを跨いで保持するゲーム進行データなので、
 * SingletonとしてGame全体から参照する。
 */
class QuestManager :
	private NonCopyable
{
public:
	static QuestManager& GetInstance()
	{
		static QuestManager instance;

		return instance;
	}

	//====================
	// ライフサイクル
	//====================
	QuestManager() = default;
	~QuestManager() = default;

	void Initialize()
	{
		m_Quests.clear();
	}

	void Finalize()
	{
		m_Quests.clear();
	}

	//====================
	// クエスト管理
	//====================

	/**
	 * @brief クエストを追加
	 * @param quest 追加するクエスト情報
	 * @return 追加されたクエストの参照
	 */
	Quest& AddQuest(
		const Quest& quest)
	{
		m_Quests.push_back(
			quest);

		return m_Quests.back();
	}
	
	/**
	 * @brief 敵を倒したことを通知
	 * @details
	 *	Scene側などから敵を倒したタイミングで呼び出す
	 *	受注中のQuestで対象のものがあれば進行度を加算
	 */
	void NotifyEnemyKilled(const std::string& targetID);

    // Replenish the board when opened, before the UI obtains quest pointers.
    void EnsureOffers(int level = 1);
    int GetRank() const;
    bool AcceptQuest(Quest& quest);
    bool ReportQuest(Quest& quest, int& rewardGold);
    std::vector<QuestSaveData> CreateSaveData() const;
    void ApplySaveData(const std::vector<QuestSaveData>& saved);

	//====================
	// クエスト取得
	//====================
	/**
	 * @brief 現在報告可能なQuestを取得する
	 * @return 報告可能Quest一覧
	 */
	std::vector<Quest*>
		GetReportableQuests();

	/**
	 * @brief 現在受注可能なQuestを取得する
	 * @return 受注可能Quest一覧
	 */
	std::vector<Quest*>
		GetAcceptableQuests();

	/**
	 * @brief 全Questを取得する
	 * @return 全Quest一覧
	 */
	const std::vector<Quest>&
		GetQuests() const
	{
		return m_Quests;
	}

private:
	//====================
	// メンバ変数
	//====================
	std::vector<Quest>
		m_Quests;
};

/**
 * @brief QuestManager簡易アクセス
 */
#define QUEST_MANAGER \
	QuestManager::GetInstance()
