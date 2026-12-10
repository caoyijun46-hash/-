// export_layer.hpp — 导出：规范化命名 + 分类目录 + 落盘。返回路径。
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "../paths.hpp"
#include "../util/util.hpp"
#include "../file/file_layer.hpp"
#include "../contract.hpp"

namespace sm::expo {

namespace fs = std::filesystem;

inline std::vector<std::string> tableToLines(const Table& t) {
    std::vector<std::string> lines;
    for (const auto& row : t) {
        std::vector<std::string> cells;
        for (const auto& cell : row) {
            std::string c = cell;
            for (char& ch : c)
                if (ch == '|' || ch == '\n' || ch == '\r') ch = '/';
            cells.push_back(c);
        }
        lines.push_back(util::join(cells, "|"));
    }
    return lines;
}

// category: student/teacher/admin/logs；返回落盘路径（失败返回空串）
inline std::string write(const std::string& category, const std::string& prefix,
                         const std::vector<std::string>& lines) {
    paths::ensureDirs();
    std::string dir = paths::kExports + "/" + category;
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string fname = prefix + "_" + util::nowStamp() + ".txt";
    std::string full = dir + "/" + fname;
    if (!file::writeLines(full, lines)) return "";
    return full;
}

}  // namespace sm::expo
