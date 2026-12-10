// import.hpp — 批量成绩导入解析。两种输入格式自动识别，all-or-nothing 由调用方保证。
#pragma once

#include <string>
#include <vector>

#include "../contract.hpp"
#include "../model/model.hpp"
#include "../repo/repos.hpp"
#include "../file/file_layer.hpp"
#include "../util/util.hpp"
#include "common.hpp"

namespace sm::biz {

struct ImportRow {
    std::string studentId;
    std::vector<std::pair<std::string, double>> scores;  // 科目 -> 分数
};

struct ImportParse {
    bool ok = false;
    std::string error;
    std::vector<ImportRow> rows;
};

// 支持：
//  A. 原始行  id|语文:88,数学:92
//  B. 表格    id|name|语文|数学|...|总分|平均|绩点   (表头以 id 开头，科目列按 Settings 名匹配)
inline ImportParse parseScoreFile(const std::string& path, const Settings& st) {
    ImportParse out;
    auto lines = file::readLines(path);
    std::vector<std::string> body;
    for (const auto& l : lines) {
        std::string t = util::trim(l);
        if (!t.empty()) body.push_back(t);
    }
    if (body.empty()) { out.error = "文件为空"; return out; }

    auto first = util::split(body[0], '|');
    bool tableMode = (first.size() >= 2 && util::trim(first[0]) == "id");

    auto isSubject = [&](const std::string& name) { return st.find(util::trim(name)) != nullptr; };

    if (tableMode) {
        std::vector<int> subjCols;
        std::vector<std::string> subjNames;
        for (size_t i = 1; i < first.size(); ++i) {
            std::string h = util::trim(first[i]);
            if (isSubject(h)) { subjCols.push_back(static_cast<int>(i)); subjNames.push_back(h); }
        }
        if (subjCols.empty()) { out.error = "表头未找到任何科目列"; return out; }
        for (size_t r = 1; r < body.size(); ++r) {
            auto f = util::split(body[r], '|');
            if (f.size() < first.size()) { out.error = "第 " + std::to_string(r + 1) + " 行列数不足"; return out; }
            ImportRow row;
            row.studentId = util::trim(f[0]);
            if (row.studentId.empty()) { out.error = "第 " + std::to_string(r + 1) + " 行学号为空"; return out; }
            for (size_t k = 0; k < subjCols.size(); ++k) {
                std::string cell = util::trim(f[subjCols[k]]);
                if (cell.empty() || cell == "-") continue;
                double v = 0;
                if (!util::parseDouble(cell, v)) {
                    out.error = "第 " + std::to_string(r + 1) + " 行 " + subjNames[k] + " 分数非法";
                    return out;
                }
                row.scores.emplace_back(subjNames[k], v);
            }
            out.rows.push_back(std::move(row));
        }
    } else {
        for (size_t r = 0; r < body.size(); ++r) {
            auto f = util::split(body[r], '|');
            if (f.size() < 1) continue;
            ImportRow row;
            row.studentId = util::trim(f[0]);
            if (row.studentId.empty()) { out.error = "第 " + std::to_string(r + 1) + " 行学号为空"; return out; }
            if (f.size() >= 2) {
                for (const auto& piece : util::split(util::trim(f[1]), ',', false)) {
                    auto kv = util::split(piece, ':', false);
                    if (kv.size() != 2) { out.error = "第 " + std::to_string(r + 1) + " 行格式错误"; return out; }
                    std::string subj = util::trim(kv[0]);
                    double v = 0;
                    if (!util::parseDouble(util::trim(kv[1]), v)) {
                        out.error = "第 " + std::to_string(r + 1) + " 行分数非法"; return out;
                    }
                    row.scores.emplace_back(subj, v);
                }
            }
            out.rows.push_back(std::move(row));
        }
    }
    out.ok = true;
    return out;
}

// 校验并应用（原子）：全部通过才写。返回逐行错误列表。
inline Outcome applyImport(ServiceContext& c, const std::vector<ImportRow>& rows,
                           const std::function<Result(const std::string&)>& accessCheck) {
    const Settings& st = c.settings.get();
    std::vector<std::string> errors;
    std::set<std::string> seen;
    Table result = makeTable({"学号", "结果"});

    for (const auto& row : rows) {
        if (seen.count(row.studentId)) { errors.push_back("学号重复: " + row.studentId); continue; }
        seen.insert(row.studentId);
        Result acc = accessCheck(row.studentId);
        if (!acc.ok) { errors.push_back(row.studentId + ": " + acc.msg); continue; }
        if (!c.students.exists(row.studentId)) { errors.push_back(row.studentId + ": 学生不存在"); continue; }
        for (const auto& sv : row.scores) {
            const Subject* s = st.find(sv.first);
            if (!s) { errors.push_back(row.studentId + ": 无此科目 " + sv.first); break; }
            if (sv.second < s->min || sv.second > s->max) {
                errors.push_back(row.studentId + ": " + sv.first + " 分数超区间");
                break;
            }
        }
    }

    if (!errors.empty()) {
        Table t = makeTable({"错误"});
        for (const auto& e : errors) addRow(t, {e});
        return Outcome{Result::make(Code::Invalid, "导入校验未通过，未写入任何数据", std::move(t)),
                       "errors=" + std::to_string(errors.size())};
    }

    for (const auto& row : rows) {
        Score& sc = c.scores.ensure(row.studentId);
        for (const auto& sv : row.scores) {
            if (ScoreItem* it = sc.find(sv.first)) it->value = sv.second;
            else sc.items.push_back({sv.first, sv.second});
        }
        addRow(result, {row.studentId, "已导入"});
    }
    c.scores.save(paths::scoreFile());
    return okOut("导入完成", std::move(result), "rows=" + std::to_string(rows.size()));
}

}  // namespace sm::biz
