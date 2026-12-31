#include "SaveManager.h"

#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <utility>

#ifdef _WIN32
#include <Windows.h>
#endif

#include "ProgressText.h"
#include "QuestManager.h"

namespace
{
    const std::filesystem::path LegacySavePath = "SaveData/SaveData.txt";

    bool IsValidSlot(int slot)
    {
        return slot >= 1 && slot <= SaveManager::SlotCount;
    }

    std::filesystem::path SlotPath(int slot)
    {
        return std::filesystem::path("SaveData") / ("Slot" + std::to_string(slot) + ".txt");
    }

    std::filesystem::path ReadPath(int slot)
    {
        auto path = SlotPath(slot);
        // 初回だけ旧セーブをスロット1として扱い、次の保存は新しい経路へ書く。
        if (slot == 1)
        {
            std::error_code error;
            if (!std::filesystem::exists(path, error) && !error)
                return LegacySavePath;
        }
        return path;
    }
    constexpr int MaxRecords = 100000;
    constexpr int MaxValue = (std::numeric_limits<int>::max)();

    std::string Prefix(const char* group, int index)
    {
        return std::string(group) + '_' + std::to_string(index) + '_';
    }

    // Validate the entire file before changing the active game.
    bool ReadSave(const std::filesystem::path& path, GameSaveData& data)
    {
        std::ifstream stream(path, std::ios::binary);
        std::vector<ProgressText::Fields> sections;
        if (!stream || !ProgressText::Read(stream, sections, false))
            return false;

        const auto& fields = sections.front();
        int version = 0, playerCount = 0, questCount = 0;
        std::string scene;
        const auto integer = [&](const std::string& key, int min, int max, int& value)
        {
            return ProgressText::Integer(fields, key, min, max, value);
        };
        const auto string = [&](const std::string& key, std::string& value)
        {
            return ProgressText::String(fields, key, value);
        };

        if (!integer("VERSION", 1, 1, version) ||
            !string("SCENE", scene) || scene != "TownScene" ||
            !integer("GOLD", 0, MaxValue, data.Gold) ||
            !integer("PLAYER_COUNT", 0, MaxRecords, playerCount) ||
            !integer("QUEST_COUNT", 0, MaxRecords, questCount))
            return false;

        // 旧セーブに項目がない場合はGameSaveDataの初期値を使う。
        if ((fields.count("DAY") && !integer("DAY", 1, MaxValue, data.Day)) ||
            (fields.count("MATERIALS") && !integer("MATERIALS", 0, MaxValue, data.MonsterMaterials)) ||
            (fields.count("POTIONS") && !integer("POTIONS", 0, MaxValue, data.Potions)))
            return false;

        for (int i = 0; i < playerCount; ++i)
        {
            const auto key = Prefix("PLAYER", i);
            std::string id;
            PlayerSaveData player;
            if (!string(key + "NAME", id) ||
                !integer(key + "MAX_HP", 1, MaxValue, player.MaxHP) ||
                !integer(key + "HP", 0, player.MaxHP, player.HP) ||
                !integer(key + "MAX_MP", 0, MaxValue, player.MaxMP) ||
                !integer(key + "MP", 0, player.MaxMP, player.MP) ||
                !integer(key + "MAX_AP", 0, MaxValue, player.MaxAP) ||
                !integer(key + "ATTACK", 0, MaxValue, player.Attack) ||
                !data.Players.emplace(id, player).second)
                return false;
        }

        std::set<std::string> ids;
        for (int i = 0; i < questCount; ++i)
        {
            const auto key = Prefix("QUEST", i);
            QuestSaveData quest;
            if (!string(key + "ID", quest.ID) || !ids.insert(quest.ID).second ||
                !string(key + "TEMPLATE", quest.TemplateID) ||
                !string(key + "NAME", quest.Name) ||
                !string(key + "TARGET", quest.TargetID) ||
                !integer(key + "STATE", 0, 3, quest.State) ||
                !integer(key + "REQUIRED", 1, MaxValue, quest.Required) ||
                !integer(key + "CURRENT", 0, quest.Required, quest.Current) ||
                !integer(key + "REWARD", 0, MaxValue, quest.RewardGold))
                return false;
            if ((quest.State == 0 && quest.Current != 0) ||
                (quest.State == 1 && quest.Current == quest.Required) ||
                (quest.State >= 2 && quest.Current != quest.Required))
                return false;

            data.Quests.push_back(std::move(quest));
        }
        return true;
    }

    bool WriteSave(const std::filesystem::path& path, const GameSaveData& data)
    {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error)
            return false;

        auto temporary = path;
        temporary += ".tmp";
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream)
            return false;

        const auto write = [&](const std::string& key, const auto& value)
        {
            stream << key << '=' << value << '\n';
        };

        write("VERSION", 1);
        write("SCENE", "TownScene");
        write("GOLD", data.Gold);
        write("DAY", data.Day);
        write("MATERIALS", data.MonsterMaterials);
        write("POTIONS", data.Potions);
        write("PLAYER_COUNT", data.Players.size());
        int index = 0;
        for (const auto& [id, player] : data.Players)
        {
            const auto key = Prefix("PLAYER", index++);
            write(key + "NAME", id);
            write(key + "HP", player.HP);
            write(key + "MAX_HP", player.MaxHP);
            write(key + "MP", player.MP);
            write(key + "MAX_MP", player.MaxMP);
            write(key + "MAX_AP", player.MaxAP);
            write(key + "ATTACK", player.Attack);
        }

        write("QUEST_COUNT", data.Quests.size());
        index = 0;
        for (const auto& quest : data.Quests)
        {
            const auto key = Prefix("QUEST", index++);
            write(key + "ID", quest.ID);
            write(key + "TEMPLATE", quest.TemplateID);
            write(key + "NAME", quest.Name);
            write(key + "TARGET", quest.TargetID);
            write(key + "STATE", quest.State);
            write(key + "CURRENT", quest.Current);
            write(key + "REQUIRED", quest.Required);
            write(key + "REWARD", quest.RewardGold);
        }
        stream.close();

        // Replace the old file only after the temporary file closed successfully.
        if (stream)
        {
#ifdef _WIN32
            if (::MoveFileExW(temporary.c_str(), path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                return true;
#else
            std::filesystem::rename(temporary, path, error);
            if (!error)
                return true;
#endif
        }
        std::filesystem::remove(temporary, error);
        return false;
    }
}

bool SaveManager::HasSaveData() const
{
    for (int slot = 1; slot <= SlotCount; ++slot)
    {
        if (InspectSlot(slot).Occupied)
            return true;
    }
    return false;
}

SaveSlotInfo SaveManager::InspectSlot(int slot) const
{
    if (!IsValidSlot(slot))
        return {};

    const auto path = ReadPath(slot);
    std::error_code error;
    if (!std::filesystem::exists(path, error))
        return {static_cast<bool>(error), false};

    GameSaveData data;
    if (!ReadSave(path, data))
        return {true, false};
    return {true, true, data.Day, data.Gold};
}

bool SaveManager::NewGame(int slot)
{
    if (!IsValidSlot(slot))
        return false;

    GameSaveData fresh;
    m_SaveFailed = !WriteSave(SlotPath(slot), fresh);
    if (m_SaveFailed)
        return false;

    m_Data = std::move(fresh);
    m_ActiveSlot = slot;
    return true;
}

bool SaveManager::Load(int slot)
{
    if (!IsValidSlot(slot))
        return false;

    GameSaveData loaded;
    if (!ReadSave(ReadPath(slot), loaded))
        return false;

    QUEST_MANAGER.ApplySaveData(loaded.Quests);
    m_Data = std::move(loaded);
    m_ActiveSlot = slot;
    m_SaveFailed = false;
    return true;
}

bool SaveManager::Save()
{
    m_Data.Quests = QUEST_MANAGER.CreateSaveData();
    m_SaveFailed = !WriteSave(SlotPath(m_ActiveSlot), m_Data);
    return !m_SaveFailed;
}
