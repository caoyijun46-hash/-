// common.hpp — 业务层共享：ServiceContext、Outcome、授权与校验助手、成绩表构造。
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "../contract.hpp"
#include "../model/model.hpp"
#include "../repo/repos.hpp"
#include "../log/log_store.hpp"
#include "../util/util.hpp"

namespace sm::biz {

// 业务处理结果 = 对外 Result + 写进日志的自定义 detail
struct Outcome {
    Result res;
    std::string detail;
};

struct ServiceContext {
    UserRepo& users;
    StudentRepo& students;
    TeacherRepo& teachers;
    ScoreRepo& scores;
    SettingsRepo& settings;
    LogStore& logs;
    std::function<Result()> reloadFromDisk;  // 恢复备份后重载，App 注入
};

inline Outcome okOut(std::string msg = "", Table data = {}, std::string detail = "") {
    return Outcome{Result::makeOk(std::move(msg), std::move(data)), std::move(detail)};
}
inline Outcome failOut(Code c, std::string msg, std::string detail = "") {
    return Outcome{Result::make(c, std::move(msg)), std::move(detail)};
}

// ---------- 通用校验 ----------
inline int utf8Len(const std::string& s) {
    int n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}

inline std::string validNameError(const std::string& raw) {
    std::string n = util::trim(raw);
    int len = utf8Len(n);
    if (len < 1 || len > 20) return "姓名需为 1-20 个字符";
    return "";
}

inline std::string validGenderError(const std::string& g) {
    if (g != "男" && g != "女") return "性别只能为男或女";
    return "";
}

inline std::string validPhoneError(const std::string& p) {
    if (p.empty()) return "手机号不能为空";
    if (p.size() != 11 || !util::isAllDigits(p)) return "手机号需为 11 位数字";
    return "";
}

// 科目名不得含文件分隔符
inline std::string validSubjectNameError(const std::string& n) {
    if (util::trim(n).empty()) return "科目名不能为空";
    if (util::hasFieldSeparator(n)) return "科目名不能包含 | : , ; = 等分隔符";
    if (utf8Len(n) > 20) return "科目名过长";
    return "";
}

// ---------- 授权 ----------
inline bool inClassList(const std::vector<Class>& list, int grade, const std::string& cls) {
    for (const auto& c : list)
        if (c.grade == grade && c.className == cls) return true;
    return false;
}

// 班级操作授权：管理员放行；教师限本人所带班级。
inline Result classAccess(const ServiceContext& c, const AuthCtx& who, int grade,
                          const std::string& cls) {
    if (who.level == Level::Admin) return Result::makeOk();
    if (who.level != Level::Teacher) return Result::deny("仅教师或管理员可操作班级数据");
    const Teacher* t = c.teachers.get(who.id);
    if (!t) return Result::deny("教师信息不存在");
    if (!inClassList(t->classes, grade, cls)) return Result::deny("只能操作本人所带班级");
    return Result::makeOk();
}

// 单个学生数据授权：管理员任意；教师限本班；学生仅自己。
inline Result studentAccess(const ServiceContext& c, const AuthCtx& who, const std::string& sid) {
    const Student* s = c.students.get(sid);
    if (who.level == Level::Admin) {
        if (!s) return Result::notFound("学生不存在");
        return Result::makeOk();
    }
    if (who.level == Level::Student) {
        if (sid != who.id) return Result::deny("无权访问他人数据");
        return Result::makeOk();
    }
    // teacher
    if (!s) return Result::notFound("学生不存在");
    const Teacher* t = c.teachers.get(who.id);
    if (!t) return Result::deny("教师信息不存在");
    if (!inClassList(t->classes, s->classInfo.grade, s->classInfo.className))
        return Result::deny("只能访问本班学生");
    return Result::makeOk();
}

// 个人信息查看授权：自取放行；教师限本班学生；管理员任意。
inline Result personViewAccess(const ServiceContext& c, const AuthCtx& who,
                               const std::string& target) {
    if (target == who.id) return Result::makeOk();
    if (who.level == Level::Admin) {
        if (!c.users.exists(target)) return Result::notFound("账号不存在");
        return Result::makeOk();
    }
    if (who.level == Level::Teacher) {
        const Student* s = c.students.get(target);
        if (!s) return Result::deny("只能查看本班学生信息");
        const Teacher* t = c.teachers.get(who.id);
        if (!t || !inClassList(t->classes, s->classInfo.grade, s->classInfo.className))
            return Result::deny("只能查看本班学生信息");
        return Result::makeOk();
    }
    return Result::deny("无权查看他人信息");
}

// ---------- 成绩表构造（按 Settings 全量） ----------
inline Table scoreTable(const Settings& st, const Score* sc) {
    Table t = makeTable({"科目", "分数"});
    double total = 0.0;
    int cnt = 0;
    for (const auto& s : st.subjects) {
        const ScoreItem* it = sc ? sc->find(s.name) : nullptr;
        if (it) {
            addRow(t, {s.name, util::formatNumber(it->value, 2)});
            total += it->value;
            ++cnt;
        } else {
            addRow(t, {s.name, "-"});
        }
    }
    addRow(t, {"总分", cnt ? util::formatNumber(total, 2) : "-"});
    addRow(t, {"平均", cnt ? util::formatNumber(total / cnt, 2) : "-"});
    return t;
}

inline std::string joinQuery(const Request& req, std::initializer_list<const char*> keys) {
    std::vector<std::string> parts;
    for (const char* k : keys) {
        if (req.has(k)) parts.push_back(std::string(k) + "=" + req.get(k));
    }
    return util::join(parts, " ");
}

}  // namespace sm::biz
