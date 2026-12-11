#pragma once

#include <charconv>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace ProgressText
{
    using Fields = std::unordered_map<std::string, std::string>;

    inline std::string Trim(const std::string& value)
    {
        const auto first = value.find_first_not_of(" \t\r");
        if (first == std::string::npos)
            return {};
        return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
    }

    // A save has one section; a template file has one section per [QUEST].
    inline bool Read(std::istream& stream, std::vector<Fields>& sections, bool templates)
    {
        std::string line;
        bool first = true;
        if (!templates)
            sections.emplace_back();

        while (std::getline(stream, line))
        {
            if (first && line.compare(0, 3, "\xEF\xBB\xBF") == 0)
                line.erase(0, 3);
            first = false;
            line = Trim(line);
            if (line.empty() || line.front() == '#')
                continue;
            if (templates && line == "[QUEST]")
            {
                sections.emplace_back();
                continue;
            }
            const auto equals = line.find('=');
            if (sections.empty() || equals == std::string::npos ||
                !sections.back().emplace(Trim(line.substr(0, equals)),
                    Trim(line.substr(equals + 1))).second)
                return false;
        }
        return stream.eof() && !stream.bad() && !sections.empty();
    }

    inline bool String(const Fields& fields, const std::string& key, std::string& out)
    {
        const auto it = fields.find(key);
        if (it == fields.end() || it->second.empty())
            return false;
        out = it->second;
        return true;
    }

    inline bool Integer(const Fields& fields, const std::string& key, int min, int max, int& out)
    {
        const auto it = fields.find(key);
        if (it == fields.end())
            return false;
        const auto& value = it->second;
        const auto result = std::from_chars(value.data(), value.data() + value.size(), out);
        return result.ec == std::errc{} && result.ptr == value.data() + value.size() &&
            out >= min && out <= max;
    }
}
