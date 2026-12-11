// services.hpp — 业务服务：返回值 Outcome{Result, detail}，由网关统一写日志。
#pragma once

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "../contract.hpp"
#include "../model/model.hpp"
#include "../token/token.hpp"
#include "../export/export_layer.hpp"
#include "common.hpp"
#include "stats.hpp"

namespace sm::biz {

// ==================== 会话 ====================
class SessionService {
public:
    explicit SessionService(ServiceContext& c) : c_(c) {}

    Outcome login(const std::string& id, const std::string& pwd) {
        const User* u = c_.users.get(id);
        if (!u) return failOut(Code::NotFound, "账号不存在", "id=" + id);
        if (u->password != pwd) return failOut(Code::Invalid, "密码错误", "id=" + id);
        if (!u->enabled) return failOut(Code::Denied, "账号已被禁用", "id=" + id);
        token_ = token::issue(u->id, u->level, c_.settings.get().ttl, c_.settings.get().key);
        Result r = Result::makeOk("登录成功");
        return Outcome{r, "id=" + id};
    }
    std::string takeToken() { return std::move(token_); }

    Outcome loginRecords(const AuthCtx& who) {
        auto logs = c_.logs.loadAll();
        Table t = makeTable({"时间", "身份"});
        for (auto it = logs.rbegin(); it != logs.rend(); ++it) {
            if (it->actorId == who.id && it->funcName == "auth.login" && it->ok)
                addRow(t, {it->time, levelName(it->level)});
        }
        return okOut("", std::move(t), "id=" + who.id);
    }

    Outcome changePassword(const AuthCtx& who, const std::string& oldPwd,
                           const std::string& newPwd) {
        User* u = c_.users.get(who.id);
        if (!u) return failOut(Code::NotFound, "账号不存在", "id=" + who.id);
        if (u->password != oldPwd) return failOut(Code::Invalid, "旧密码错误", "id=" + who.id);
        if (newPwd.size() < 6) return failOut(Code::Invalid, "新密码至少 6 位", "id=" + who.id);
        u->password = newPwd;
        c_.users.save(paths::userFile());
        return okOut("密码已修改", {}, "id=" + who.id);
    }

private:
    ServiceContext& c_;
    std::string token_;
};

// ==================== 个人信息 ====================
class ProfileService {
public:
    explicit ProfileService(ServiceContext& c) : c_(c) {}

    Outcome info(const AuthCtx& who, const Request& req) {
        std::string target = req.has("id") ? req.get("id") : who.id;
        Result acc = personViewAccess(c_, who, target);
        if (!acc.ok) return failOut(acc.code, acc.msg, "target=" + target);
        const User* u = c_.users.get(target);
        if (!u) return failOut(Code::NotFound, "账号不存在", "target=" + target);
        Table t = makeTable({"字段", "值"});
        if (const Student* s = c_.students.get(target)) {
            addRow(t, {"id", s->id});
            addRow(t, {"name", s->name});
            addRow(t, {"gender", s->gender});
            addRow(t, {"phone", s->phone});
            addRow(t, {"role", "student"});
            addRow(t, {"grade", std::to_string(s->classInfo.grade)});
            addRow(t, {"class", s->classInfo.className});
        } else if (const Teacher* te = c_.teachers.get(target)) {
            addRow(t, {"id", te->id});
            addRow(t, {"name", te->name});
            addRow(t, {"gender", te->gender});
            addRow(t, {"phone", te->phone});
            addRow(t, {"role", "teacher"});
            std::vector<std::string> cs;
            for (const auto& cl : te->classes)
                cs.push_back(std::to_string(cl.grade) + ":" + cl.className);
            addRow(t, {"classes", util::join(cs, ";")});
        } else {
            return failOut(Code::NotFound, "该账号无个人信息", "target=" + target);
        }
        return okOut("", std::move(t), "target=" + target);
    }

private:
    ServiceContext& c_;
};

// ==================== 成绩查看 / 学情 / 分布 ====================
class ScoreService {
public:
    explicit ScoreService(ServiceContext& c) : c_(c) {}

    Outcome view(const AuthCtx& who, const Request& req) {
        std::string target = req.has("id") ? req.get("id") : who.id;
        Result acc = studentAccess(c_, who, target);
        if (!acc.ok) return failOut(acc.code, acc.msg, "target=" + target);
        return okOut("", scoreTable(c_.settings.get(), c_.scores.get(target)), "target=" + target);
    }

    Outcome personal(const AuthCtx& who, const Request& req) {
        std::string target = req.has("id") ? req.get("id") : who.id;
        Result acc = studentAccess(c_, who, target);
        if (!acc.ok) return failOut(acc.code, acc.msg, "target=" + target);
        const Student* stu = c_.students.get(target);
        if (!stu) return failOut(Code::NotFound, "学生不存在", "target=" + target);
        const Settings& st = c_.settings.get();

        std::vector<StudentAgg> peers =
            aggregateClass(c_, stu->classInfo.grade, stu->classInfo.className);
        int total_ = static_cast<int>(peers.size());

        // 目标自身聚合
        StudentAgg self;
        bool found = false;
        for (const auto& a : peers) if (a.id == target) { self = a; found = true; }
        if (!found) return failOut(Code::NotFound, "学生不存在", "target=" + target);

        // 各键排名
        auto rankOf = [&](const std::string& key, bool hasValue) -> int {
            std::vector<std::pair<std::string, double>> keyed;
            for (const auto& a : peers) {
                double v;
                if (key == "total") { if (a.recorded == 0) continue; v = a.total; }
                else if (key == "average") { if (a.recorded == 0) continue; v = a.average; }
                else { auto it = a.subject.find(key); if (it == a.subject.end()) continue; v = it->second; }
                keyed.emplace_back(a.id, v);
            }
            if (!hasValue) return -1;
            auto ranks = competitiveRanks(keyed, false);
            auto it = ranks.find(target);
            return it == ranks.end() ? -1 : it->second;
        };

        Table t = makeTable({"统计项", "数值", "班级排名", "班级人数"});
        std::string gpaStr = self.recorded ? util::formatNumber(self.gpa, 2) : "-";
        addRow(t, {"绩点", gpaStr, "-", std::to_string(total_)});
        addRow(t, {"总分", self.recorded ? util::formatNumber(self.total, 2) : "-",
                   self.recorded ? std::to_string(rankOf("total", true)) : "-", std::to_string(total_)});
        addRow(t, {"平均", self.recorded ? util::formatNumber(self.average, 2) : "-",
                   self.recorded ? std::to_string(rankOf("average", true)) : "-", std::to_string(total_)});
        for (const auto& subj : st.subjects) {
            auto it = self.subject.find(subj.name);
            bool has = it != self.subject.end();
            addRow(t, {subj.name, has ? util::formatNumber(it->second, 2) : "-",
                       has ? std::to_string(rankOf(subj.name, true)) : "-", std::to_string(total_)});
        }
        return okOut("", std::move(t), "target=" + target);
    }

    Outcome distribution(const AuthCtx& who, const Request& req) {
        int grade = 0;
        std::string cls = req.get("class");
        if (!util::parseInt(req.get("grade"), grade) || cls.empty())
            return failOut(Code::Invalid, "需提供年级与班级", joinQuery(req, {"grade", "class"}));
        Result acc = classAccess(c_, who, grade, cls);
        if (!acc.ok) return failOut(acc.code, acc.msg, joinQuery(req, {"grade", "class"}));
        std::string subject = req.get("subject");
        return okOut("", distributionTable(c_, grade, cls, subject),
                     joinQuery(req, {"grade", "class", "subject"}));
    }

private:
    ServiceContext& c_;
};

// ==================== 学生（只读 + 导出） ====================
class StudentService {
public:
    explicit StudentService(ServiceContext& c) : c_(c) {}

    Outcome exportReport(const AuthCtx& who, const Request& req) {
        std::string subject = req.get("subject");
        const Settings& st = c_.settings.get();
        Table full = scoreTable(st, c_.scores.get(who.id));
        Table out = makeTable({"科目", "分数"});
        for (size_t i = 1; i < full.size(); ++i) {
            if (!subject.empty() && full[i][0] != subject) continue;
            out.push_back(full[i]);
        }
        if (!subject.empty()) {
            bool exist = st.find(subject) != nullptr;
            if (!exist) return failOut(Code::Invalid, "无此科目", "subject=" + subject);
        }
        std::string path = expo::write("student", "report_" + who.id, expo::tableToLines(out));
        if (path.empty()) return failOut(Code::IO, "导出失败", "id=" + who.id);
        Table t = makeTable({"路径"});
        addRow(t, {path});
        return okOut("已导出", std::move(t), "id=" + who.id + " path=" + path);
    }

private:
    ServiceContext& c_;
};

}  // namespace sm::biz
