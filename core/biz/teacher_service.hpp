// teacher_service.hpp — 教师业务：限本人所带班级。
#pragma once

#include <string>
#include <vector>

#include "common.hpp"
#include "stats.hpp"
#include "import.hpp"
#include "../export/export_layer.hpp"

namespace sm::biz {

class TeacherService {
public:
    explicit TeacherService(ServiceContext& c) : c_(c) {}

    Outcome listStudents(const AuthCtx& who, const Request& req) {
        int grade = 0;
        std::string cls = req.get("class");
        if (!util::parseInt(req.get("grade"), grade) || cls.empty())
            return failOut(Code::Invalid, "需提供年级与班级", joinQuery(req, {"grade", "class"}));
        Result acc = classAccess(c_, who, grade, cls);
        if (!acc.ok) return failOut(acc.code, acc.msg, joinQuery(req, {"grade", "class"}));
        std::string kw = req.get("keyword");
        Table t = makeTable({"id", "name", "gender", "phone", "grade", "class"});
        for (const Student& s : c_.students.ofClass(grade, cls)) {
            if (!kw.empty() && !util::containsCI(s.id, kw) && !util::containsCI(s.name, kw)) continue;
            addRow(t, {s.id, s.name, s.gender, s.phone, std::to_string(s.classInfo.grade),
                       s.classInfo.className});
        }
        return okOut("", std::move(t), joinQuery(req, {"grade", "class", "keyword"}));
    }

    Outcome editStudent(const AuthCtx& who, const Request& req) {
        std::string id = req.get("id");
        if (id.empty()) return failOut(Code::Invalid, "缺少学号", "");
        Result acc = studentAccess(c_, who, id);
        if (!acc.ok) return failOut(acc.code, acc.msg, "id=" + id);
        Student* s = c_.students.get(id);
        if (!s) return failOut(Code::NotFound, "学生不存在", "id=" + id);

        // 先整体校验，全部通过再写入，避免部分更新（改了一半就报错）
        if (req.has("name")) {
            std::string e = validNameError(req.get("name"));
            if (!e.empty()) return failOut(Code::Invalid, e, "id=" + id);
        }
        if (req.has("gender")) {
            std::string e = validGenderError(req.get("gender"));
            if (!e.empty()) return failOut(Code::Invalid, e, "id=" + id);
        }
        if (req.has("phone")) {
            std::string e = validPhoneError(req.get("phone"));
            if (!e.empty()) return failOut(Code::Invalid, e, "id=" + id);
        }
        if (req.has("name")) s->name = util::trim(req.get("name"));
        if (req.has("gender")) s->gender = req.get("gender");
        if (req.has("phone")) s->phone = req.get("phone");
        c_.students.save(paths::studentFile());
        Table t = makeTable({"id", "name", "gender", "phone", "grade", "class"});
        addRow(t, {s->id, s->name, s->gender, s->phone, std::to_string(s->classInfo.grade),
                   s->classInfo.className});
        return okOut("已保存", std::move(t), joinQuery(req, {"id", "name", "gender", "phone"}));
    }

    Outcome setScore(const AuthCtx& who, const Request& req) {
        std::string id = req.get("id");
        std::string subj = req.get("subject");
        double value = 0;
        if (id.empty() || subj.empty()) return failOut(Code::Invalid, "缺少学号或科目", "id=" + id);
        if (!util::parseDouble(req.get("value"), value))
            return failOut(Code::Invalid, "分数格式错误", "id=" + id + " subject=" + subj);
        Result acc = studentAccess(c_, who, id);
        if (!acc.ok) return failOut(acc.code, acc.msg, "id=" + id);
        const Subject* s = c_.settings.get().find(subj);
        if (!s) return failOut(Code::Invalid, "无此科目", "subject=" + subj);
        if (value < s->min || value > s->max)
            return failOut(Code::Invalid,
                           "分数需在 " + util::formatNumber(s->min, 2) + "–" +
                               util::formatNumber(s->max, 2) + " 之间",
                           "id=" + id + " value=" + util::formatNumber(value, 2));
        Score& sc = c_.scores.ensure(id);
        if (ScoreItem* it = sc.find(subj)) it->value = value;
        else sc.items.push_back({subj, value});
        c_.scores.save(paths::scoreFile());
        return okOut("已录入", scoreTable(c_.settings.get(), &sc),
                     "id=" + id + " subject=" + subj + " value=" + util::formatNumber(value, 2));
    }

    Outcome delScore(const AuthCtx& who, const Request& req) {
        std::string id = req.get("id");
        std::string subj = req.get("subject");
        if (id.empty() || subj.empty()) return failOut(Code::Invalid, "缺少学号或科目", "id=" + id);
        Result acc = studentAccess(c_, who, id);
        if (!acc.ok) return failOut(acc.code, acc.msg, "id=" + id);
        const Subject* s = c_.settings.get().find(subj);
        if (!s) return failOut(Code::Invalid, "无此科目", "subject=" + subj);
        Score* sc = c_.scores.get(id);
        if (!sc || !sc->find(subj)) return failOut(Code::NotFound, "该生无此科目成绩", "id=" + id);
        auto& items = sc->items;
        items.erase(std::remove_if(items.begin(), items.end(),
                                   [&](const ScoreItem& it) { return it.subject == subj; }),
                    items.end());
        c_.scores.save(paths::scoreFile());
        return okOut("已删除", scoreTable(c_.settings.get(), sc),
                     "id=" + id + " subject=" + subj);
    }

    Outcome ranking(const AuthCtx& who, const Request& req) {
        int grade = 0;
        std::string cls = req.get("class");
        if (!util::parseInt(req.get("grade"), grade) || cls.empty())
            return failOut(Code::Invalid, "需提供年级与班级", joinQuery(req, {"grade", "class"}));
        Result acc = classAccess(c_, who, grade, cls);
        if (!acc.ok) return failOut(acc.code, acc.msg, joinQuery(req, {"grade", "class"}));
        std::string subject = req.get("subject");
        std::string order = req.get("order", "desc");
        bool ascending = (order == "asc");
        const Settings& st = c_.settings.get();
        if (!subject.empty() && !st.find(subject))
            return failOut(Code::Invalid, "无此科目", "subject=" + subject);

        auto peers = aggregateClass(c_, grade, cls);
        std::vector<std::pair<std::string, double>> keyed;
        for (const auto& a : peers) {
            if (subject.empty()) {
                if (a.recorded > 0) keyed.emplace_back(a.id, a.total);
            } else {
                auto it = a.subject.find(subject);
                if (it != a.subject.end()) keyed.emplace_back(a.id, it->second);
            }
        }
        auto ranks = competitiveRanks(keyed, ascending);
        // 排序输出：有名次的在前按名次，无名次的在后
        std::sort(peers.begin(), peers.end(), [&](const StudentAgg& x, const StudentAgg& y) {
            auto rx = ranks.find(x.id), ry = ranks.find(y.id);
            bool hx = rx != ranks.end(), hy = ry != ranks.end();
            if (hx != hy) return hx;
            if (hx && rx->second != ry->second) return rx->second < ry->second;
            return x.id < y.id;
        });

        std::vector<std::string> header = {"rank", "id", "name"};
        for (const auto& s : st.subjects) header.push_back(s.name);
        header.push_back("总分");
        header.push_back("平均");
        header.push_back("绩点");
        Table t = makeTable(header);
        for (const auto& a : peers) {
            Row row;
            auto r = ranks.find(a.id);
            row.push_back(r == ranks.end() ? "-" : std::to_string(r->second));
            row.push_back(a.id);
            row.push_back(a.name);
            for (const auto& s : st.subjects) {
                auto it = a.subject.find(s.name);
                row.push_back(it == a.subject.end() ? "-" : util::formatNumber(it->second, 2));
            }
            row.push_back(a.recorded ? util::formatNumber(a.total, 2) : "-");
            row.push_back(a.recorded ? util::formatNumber(a.average, 2) : "-");
            row.push_back(a.recorded ? util::formatNumber(a.gpa, 2) : "-");
            addRow(t, std::move(row));
        }
        return okOut("", std::move(t), joinQuery(req, {"grade", "class", "subject", "order"}));
    }

    Outcome stats(const AuthCtx& who, const Request& req) {
        int grade = 0;
        std::string cls = req.get("class");
        if (!util::parseInt(req.get("grade"), grade) || cls.empty())
            return failOut(Code::Invalid, "需提供年级与班级", joinQuery(req, {"grade", "class"}));
        Result acc = classAccess(c_, who, grade, cls);
        if (!acc.ok) return failOut(acc.code, acc.msg, joinQuery(req, {"grade", "class"}));
        return okOut("", classStatsTable(c_, grade, cls), joinQuery(req, {"grade", "class"}));
    }

    Outcome exportData(const AuthCtx& who, const Request& req) {
        int grade = 0;
        std::string cls = req.get("class");
        std::string kind = req.get("kind", "scores");
        if (!util::parseInt(req.get("grade"), grade) || cls.empty())
            return failOut(Code::Invalid, "需提供年级与班级", joinQuery(req, {"grade", "class"}));
        Result acc = classAccess(c_, who, grade, cls);
        if (!acc.ok) return failOut(acc.code, acc.msg, joinQuery(req, {"grade", "class"}));

        Table data;
        std::string prefix;
        if (kind == "info") {
            data = makeTable({"id", "name", "gender", "phone", "grade", "class"});
            for (const Student& s : c_.students.ofClass(grade, cls))
                addRow(data, {s.id, s.name, s.gender, s.phone, std::to_string(s.classInfo.grade), s.classInfo.className});
            prefix = "info";
        } else if (kind == "scores") {
            data = rankingTable(c_, grade, cls, "", true, false);
            prefix = "scores";
        } else if (kind == "ranking") {
            data = rankingTable(c_, grade, cls, "", false, true);
            prefix = "ranking";
        } else if (kind == "stats") {
            data = classStatsTable(c_, grade, cls);
            prefix = "stats";
        } else {
            return failOut(Code::Invalid, "未知导出类型", "kind=" + kind);
        }
        std::string path = expo::write("teacher", prefix + "_" + std::to_string(grade) + cls,
                                       expo::tableToLines(data));
        if (path.empty()) return failOut(Code::IO, "导出失败", "");
        Table t = makeTable({"路径"});
        addRow(t, {path});
        return okOut("已导出", std::move(t), joinQuery(req, {"grade", "class", "kind"}));
    }

    Outcome importScores(const AuthCtx& who, const Request& req) {
        int grade = 0;
        std::string cls = req.get("class");
        std::string path = req.get("file");
        if (!util::parseInt(req.get("grade"), grade) || cls.empty() || path.empty())
            return failOut(Code::Invalid, "需提供年级、班级与文件路径", "");
        Result acc = classAccess(c_, who, grade, cls);
        if (!acc.ok) return failOut(acc.code, acc.msg, joinQuery(req, {"grade", "class"}));
        ImportParse p = parseScoreFile(path, c_.settings.get());
        if (!p.ok) {
            // 区分“文件不存在”与“内容有问题”，避免误导为“文件为空”
            if (!file::exists(path))
                return failOut(Code::NotFound, "找不到文件：" + path, "file=" + path);
            return failOut(Code::Invalid, "文件解析失败: " + p.error, "file=" + path);
        }
        return applyImport(c_, p.rows, [&](const std::string& sid) -> Result {
            const Student* s = c_.students.get(sid);
            if (!s) return Result::notFound("学生不存在");
            if (s->classInfo.grade != grade || s->classInfo.className != cls)
                return Result::deny("学生不在本班");
            return Result::makeOk();
        });
    }

private:
    // 导出用：班级成绩单/排名表
    static Table rankingTable(ServiceContext& c, int grade, const std::string& cls,
                              const std::string& subject, bool withGpa, bool withRank) {
        const Settings& st = c.settings.get();
        auto peers = aggregateClass(c, grade, cls);
        (void)subject;
        // rank 列：按总分竞争排名（与 ranking() 同规则）；未录成绩的不参与
        std::vector<std::pair<std::string, double>> keyed;
        for (const auto& a : peers)
            if (a.recorded > 0) keyed.emplace_back(a.id, a.total);
        auto ranks = competitiveRanks(keyed, false);
        std::vector<std::string> header;
        if (withRank) header.push_back("rank");
        header.push_back("id");
        header.push_back("name");
        for (const auto& s : st.subjects) header.push_back(s.name);
        header.push_back("总分");
        header.push_back("平均");
        if (withGpa) header.push_back("绩点");
        Table t = makeTable(header);
        for (const auto& a : peers) {
            Row row;
            if (withRank) {
                auto r = ranks.find(a.id);
                row.push_back(r == ranks.end() ? "-" : std::to_string(r->second));
            }
            row.push_back(a.id);
            row.push_back(a.name);
            for (const auto& s : st.subjects) {
                auto it = a.subject.find(s.name);
                row.push_back(it == a.subject.end() ? "-" : util::formatNumber(it->second, 2));
            }
            row.push_back(a.recorded ? util::formatNumber(a.total, 2) : "-");
            row.push_back(a.recorded ? util::formatNumber(a.average, 2) : "-");
            if (withGpa) row.push_back(a.recorded ? util::formatNumber(a.gpa, 2) : "-");
            addRow(t, std::move(row));
        }
        return t;
    }

    ServiceContext& c_;
};

}  // namespace sm::biz
