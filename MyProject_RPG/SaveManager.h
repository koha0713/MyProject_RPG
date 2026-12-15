#pragma once

#include <map>
#include <string>
#include <vector>

struct PlayerSaveData
{
    int HP = 0;
    int MaxHP = 0;
    int MP = 0;
    int MaxMP = 0;
    int MaxAP = 0;
    int Attack = 0;
};

struct QuestSaveData
{
    std::string ID;
    std::string TemplateID;
    std::string Name;
    std::string TargetID;
    int State = 0;
    int Current = 0;
    int Required = 1;
    int RewardGold = 0;
};

struct GameSaveData
{
    int Gold = 0;
    int Day = 1;
    int MonsterMaterials = 0;
    int Potions = 0;
    std::map<std::string, PlayerSaveData> Players;
    std::vector<QuestSaveData> Quests;
};

class SaveManager
{
public:
    static SaveManager& GetInstance()
    {
        static SaveManager instance;
        return instance;
    }

    // 新規開始ではメモリだけ初期化し、既存ファイルは次の保存まで保持する。
    void NewGame() { m_Data = {}; m_SaveFailed = false; }
    bool HasSaveData() const;
    bool Load();
    bool Save();
    bool SaveFailed() const { return m_SaveFailed; }
    GameSaveData& Data() { return m_Data; }
    const GameSaveData& Data() const { return m_Data; }

private:
    GameSaveData m_Data;
    bool m_SaveFailed = false;
};

#define SAVE_MANAGER SaveManager::GetInstance()

