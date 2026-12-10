// file_layer.hpp — 文件层：按行读成 vector<string>、整写、追加。只做 IO。
#pragma once

#include <fstream>
#include <string>
#include <vector>

namespace sm::file {

inline std::vector<std::string> readLines(const std::string& path) {
    std::vector<std::string> lines;
    std::ifstream in(path, std::ios::binary);
    if (!in) return lines;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

inline bool exists(const std::string& path) { return std::ifstream(path, std::ios::binary).good(); }

inline bool writeLines(const std::string& path, const std::vector<std::string>& lines) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    for (const auto& l : lines) out << l << '\n';
    return static_cast<bool>(out);
}

inline bool appendLine(const std::string& path, const std::string& line) {
    std::ofstream out(path, std::ios::binary | std::ios::app);
    if (!out) return false;
    out << line << '\n';
    return static_cast<bool>(out);
}

}  // namespace sm::file
