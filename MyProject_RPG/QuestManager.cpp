#include "QuestManager.h"

#include <algorithm>
#include <random>
#include <set>
#include "ProgressText.h"

void QuestManager::NotifyEnemyKilled(const std::string& targetID)
{
	for (Quest& quest :
		m_Quests)
	{
		if (!quest.IsActive())
		{
			continue;
		}

		if (quest.GetType() !=
			QuestType::KillEnemy)
		{
			continue;
		}

		if (quest.GetTargetID() == targetID)
			quest.AddProgress();
	}
}

std::vector<Quest*>
QuestManager::GetReportableQuests()
{
	std::vector<Quest*>
		result;

	for (Quest& quest :
		m_Quests)
	{
		if (quest.IsReadyToReport())
		{
			result.push_back(
				&quest);
		}
	}

	return result;
}

std::vector<Quest*>
QuestManager::GetAcceptableQuests()
{
	std::vector<Quest*>
		result;

	for (Quest& quest :
		m_Quests)
	{
		if (quest.GetState() ==
			QuestState::Inactive)
		{
			result.push_back(
				&quest);
		}
	}

	return result;
}

namespace
{
    struct QuestTemplate
    {
        std::string ID;
        std::string Name;
        std::string Target;
        int MinRank = 0, MaxRank = 0, MinLevel = 0, MaxLevel = 0;
        int MinCount = 0, MaxCount = 0, BaseGold = 0, GoldPerCount = 0, Weight = 0;
    };

    std::vector<QuestTemplate> LoadTemplates()
    {
        std::ifstream stream("Assets/Data/Quest/DefeatQuest.txt", std::ios::binary);
        std::vector<ProgressText::Fields> sections;
        if (!stream || !ProgressText::Read(stream, sections, true))
            return {};

        std::vector<QuestTemplate> result;
        std::set<std::string> ids;
        for (const auto& fields : sections)
        {
            QuestTemplate q;
            std::string type;
            const auto read = [&fields](const char* key, int min, int max, int& value)
            {
                return ProgressText::Integer(fields, key, min, max, value);
            };

            if (!ProgressText::String(fields, "ID", q.ID) ||
                !ProgressText::String(fields, "NAME", q.Name) ||
                !ProgressText::String(fields, "TYPE", type) || type != "DEFEAT" ||
                !ProgressText::String(fields, "TARGET_ID", q.Target) ||
                !read("MIN_RANK", 1, 100, q.MinRank) ||
                !read("MAX_RANK", q.MinRank, 100, q.MaxRank) ||
                !read("MIN_LEVEL", 1, 100, q.MinLevel) ||
                !read("MAX_LEVEL", q.MinLevel, 100, q.MaxLevel) ||
                !read("MIN_COUNT", 1, 1000, q.MinCount) ||
                !read("MAX_COUNT", q.MinCount, 1000, q.MaxCount) ||
                !read("BASE_GOLD", 0, 100000, q.BaseGold) ||
                !read("GOLD_PER_COUNT", 0, 100000, q.GoldPerCount) ||
                !read("WEIGHT", 1, 100000, q.Weight) ||
                !ids.insert(q.ID).second)
                continue;

            result.push_back(q);
        }
        return result;
    }
}

int QuestManager::GetRank() const
{
    auto completed = std::count_if(m_Quests.begin(), m_Quests.end(),
        [](const Quest& quest) { return quest.IsCompleted(); });
    return 1 + static_cast<int>((std::min)(completed / 3, decltype(completed){2}));
}

void QuestManager::EnsureOffers(int level)
{
    constexpr int BoardSize = 3;
    int offers = 0;
    std::set<std::string> offeredTemplates;
    for (const auto& quest : m_Quests)
    {
        if (quest.GetState() == QuestState::Inactive)
        {
            ++offers;
            offeredTemplates.insert(quest.CreateSaveData().TemplateID);
        }
    }
    if (offers >= BoardSize)
        return;

    const auto templates = LoadTemplates();
    const int rank = GetRank();
    static std::mt19937 rng(std::random_device{}());

    while (offers < BoardSize)
    {
        std::vector<const QuestTemplate*> eligible;
        std::vector<double> weights;
        for (const auto& entry : templates)
        {
            if (rank < entry.MinRank || rank > entry.MaxRank ||
                level < entry.MinLevel || level > entry.MaxLevel ||
                offeredTemplates.count(entry.ID))
                continue;

            eligible.push_back(&entry);
            weights.push_back(entry.Weight);
        }
        if (eligible.empty())
            return;

        const auto& chosen = *eligible[std::discrete_distribution<std::size_t>(
            weights.begin(), weights.end())(rng)];
        const int count = std::uniform_int_distribution<int>(
            chosen.MinCount, chosen.MaxCount)(rng);

        Quest quest;
        quest.ApplySaveData({"hunt_" + std::to_string(m_Quests.size() + 1),
            chosen.ID, chosen.Name, chosen.Target, 0, 0, count,
            chosen.BaseGold + chosen.GoldPerCount * count});
        m_Quests.push_back(quest);
        offeredTemplates.insert(chosen.ID);
        ++offers;
    }
}

bool QuestManager::AcceptQuest(Quest& quest)
{
    if (quest.GetState() != QuestState::Inactive)
        return false;
    quest.Accept();
    return true;
}

bool QuestManager::ReportQuest(Quest& quest, int& rewardGold)
{
    rewardGold = 0;
    if (!quest.Report())
        return false;

    rewardGold = quest.GetRewardGold();
    return true;
}

std::vector<QuestSaveData> QuestManager::CreateSaveData() const
{
    std::vector<QuestSaveData> result;
    result.reserve(m_Quests.size());
    for (const auto& quest : m_Quests)
        result.push_back(quest.CreateSaveData());
    return result;
}

void QuestManager::ApplySaveData(const std::vector<QuestSaveData>& saved)
{
    std::vector<Quest> restored;
    restored.reserve(saved.size());
    for (const auto& data : saved)
    {
        Quest quest;
        quest.ApplySaveData(data);
        restored.push_back(quest);
    }
    m_Quests.swap(restored);
}
