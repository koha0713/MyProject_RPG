#pragma once
#include <Windows.h>
#include <string>

inline std::wstring QuestDisplayName(const std::string& name)
{
    // 旧セーブに保存された既定の英語名も表示時に日本語へ変換する。
    if (name == "First Hunt") return L"初めての討伐";
    if (name == "Roadside Trouble") return L"街道の魔物退治";
    if (name == "Field Patrol") return L"草原の見回り";
    if (name == "Guild Request") return L"ギルドの討伐依頼";
    if (name == "Veteran Hunt") return L"熟練者向けの討伐";
    if (name.empty())
        return {};

    // クエスト定義とセーブの名前は UTF-8。描画用に UTF-16 へ変換する。
    const int bytes = static_cast<int>(name.size());
    const int size = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, name.data(), bytes, nullptr, 0);
    if (size <= 0)
        return L"依頼名を表示できません";

    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, name.data(), bytes, result.data(), size);
    return result;
}
