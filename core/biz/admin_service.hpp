// admin_service.hpp — 管理员业务：全局账号、全量数据、配置、日志、备份恢复。
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "common.hpp"
#include "stats.hpp"
#include "import.hpp"
#include "../export/export_layer.hpp"
#include "../paths.hpp"
#include "../token/token.hpp"

namespace sm::biz {

namespace fs = std::filesystem;

struct BatchItem {
    std::string id, name, gender, phone, grade, className, classes, password, enabled, newPassword, level;
};

class AdminService {
public:
    explicit AdminService(ServiceContext& c) : c_(c) {}

    // ---------- 账号列表 ----------
    Outcome listUsers(const AuthCtx&, const Request& req) {
        std::string kw = req.get("keyword");
        std::string lvlFilter = req.get("level");
        std::string enFilter = req.get("enabled");
        Table t = makeTable({"id", "level", "enabled", "name", "grade", "class"});
        for (const User& u : c_.users.all()) {
            if (!lvlFilter.empty() && std::to_string(static_cast<int>(u.level)) != lvlFilter) continue;
            if (!enFilter.empty()) {
                bool want = (enFilter == "1" || enFilter == "true");
                if (u.enabled != want) continue;
            }
            std::string name = "-", grade = "-", cls = "-";
            if (const Student* s = c_.students.get(u.id)) {
                name = s->name; grade = std::to_string(s->classInfo.grade); cls = s->classInfo.className;
            } else if (const Teacher* te = c_.teachers.get(u.id)) {
                name = te->name;
            }
            if (!kw.empty() && !util::containsCI(u.id, kw) && !util::containsCI(name, kw)) continue;
            addRow(t, {u.id, levelName(u.level), u.enabled ? "启用" : "停用", name, grade, cls});
        }
        return okOut("", std::move(t), joinQuery(req, {"level", "keyword", "enabled"}));
    }

    // ---------- 全量数据总览 ----------
    // 一表覆盖 学生信息 / 教师信息 / 成绩摘要，以 id 为主键。固定列，科目变化不影响表结构；
    // 逐科明细由前端点行后调用 score.view 取。
    Outcome roster(const AuthCtx&, const Request& req) {
        const Settings& st = c_.settings.get();
        std::string lvFilter = req.get("level");
        std::string kw = req.get("keyword");
        struct Row { Level lv; std::string id; std::string grade, cls; };
        std::vector<Row> order;
        for (const Student& s : c_.students.all())
            order.push_back({Level::Student, s.id, std::to_string(s.classInfo.grade), s.classInfo.className});
        for (const Teacher& t : c_.teachers.all())
            order.push_back({Level::Teacher, t.id, "", ""});
        for (const User& u : c_.users.all())
            if (u.level == Level::Admin) order.push_back({Level::Admin, u.id, "", ""});
        std::sort(order.begin(), order.end(), [](const Row& a, const Row& b) {
            if (a.lv != b.lv) return static_cast<int>(a.lv) < static_cast<int>(b.lv);
            if (a.grade != b.grade) return a.grade < b.grade;
            if (a.cls != b.cls) return a.cls < b.cls;
            return a.id < b.id;
        });
        auto matchKw = [&](const std::string& id, const std::string& name) {
            return kw.empty() || util::containsCI(id, kw) || util::containsCI(name, kw);
        };

        Table t = makeTable({"id", "level", "name", "gender", "phone", "enabled",
                             "grade", "class", "classes", "总分", "平均", "绩点"});
        for (const auto& r : order) {
            const User* u = c_.users.get(r.id);
            std::string enabled = (u && u->enabled) ? "1" : "0";
            std::string lv = std::to_string(static_cast<int>(r.lv));
            if (!lvFilter.empty() && lvFilter != lv) continue;
            if (r.lv == Level::Student) {
                const Student* s = c_.students.get(r.id);
                if (!matchKw(s->id, s->name)) continue;
                const Score* sc = c_.scores.get(r.id);
                double total = 0.0, weighted = 0.0, creditSum = 0.0;
                int recorded = 0;
                for (const auto& subj : st.subjects) {
                    const ScoreItem* it = sc ? sc->find(subj.name) : nullptr;
                    if (!it) continue;
                    total += it->value;
                    ++recorded;
                    weighted += subjectPoint(it->value) * subj.credit;
                    creditSum += subj.credit;
                }
                std::string avg = recorded ? util::formatNumber(total / recorded, 2) : "-";
                std::string gpa = (creditSum > 0.0 && recorded) ? util::formatNumber(weighted / creditSum, 2) : "-";
                std::string tot = recorded ? util::formatNumber(total, 2) : "-";
                addRow(t, {s->id, lv, s->name, s->gender, s->phone, enabled,
                           std::to_string(s->classInfo.grade), s->classInfo.className, "-", tot, avg, gpa});
            } else if (r.lv == Level::Teacher) {
                const Teacher* te = c_.teachers.get(r.id);
                if (!matchKw(te->id, te->name)) continue;
                std::vector<std::string> cs;
                for (const auto& cl : te->classes) cs.push_back(std::to_string(cl.grade) + ":" + cl.className);
                addRow(t, {te->id, lv, te->name, te->gender, te->phone, enabled,
                           "-", "-", util::join(cs, ";"), "-", "-", "-"});
            } else {
                if (!matchKw(r.id, "")) continue;
                addRow(t, {r.id, lv, "-", "-", "-", enabled, "-", "-", "-", "-", "-", "-"});
            }
        }
        return okOut("", std::move(t), joinQuery(req, {"level", "keyword"}));
    }

    // ---------- 批量创建 ----------
    Outcome createUsers(const AuthCtx&, const Request& req) {
        int count = 0;
        if (!util::parseInt(req.get("count"), count) || count <= 0)
            return failOut(Code::Invalid, "count 无效", "");
        auto items = collectBatch(req, count);

        std::set<std::string> seen;
        std::vector<std::string> errors;
        // 第一遍全量校验
        for (int i = 0; i < count; ++i) {
            const BatchItem& b = items[i];
            std::string tag = "r" + std::to_string(i) + "(" + b.id + "): ";
            if (b.id.empty()) { errors.push_back(tag + "学号为空"); continue; }
            if (seen.count(b.id)) { errors.push_back(tag + "批内学号重复"); continue; }
            seen.insert(b.id);
            if (c_.users.exists(b.id)) { errors.push_back(tag + "学号已存在"); continue; }
            std::string lv = b.level.empty() ? "1" : b.level;
            if (lv == "3") { errors.push_back(tag + "不允许多建管理员"); continue; }
            if (lv != "1" && lv != "2") { errors.push_back(tag + "level 非法"); continue; }
            if (!validNameError(b.name).empty()) errors.push_back(tag + validNameError(b.name));
            if (!validGenderError(b.gender).empty()) errors.push_back(tag + validGenderError(b.gender));
            if (!validPhoneError(b.phone).empty()) errors.push_back(tag + validPhoneError(b.phone));
            if (lv == "1") {
                int g = 0;
                if (!util::parseInt(b.grade, g)) errors.push_back(tag + "年级非法");
                if (util::trim(b.className).empty()) errors.push_back(tag + "班级为空");
            }
            std::string pwd = b.password.empty() ? "123456" : b.password;
            if (pwd.size() < 6) errors.push_back(tag + "密码至少 6 位");
        }
        if (!errors.empty()) return errorsOut(errors);

        // 第二遍写入
        for (int i = 0; i < count; ++i) {
            const BatchItem& b = items[i];
            std::string lv = b.level.empty() ? "1" : b.level;
            User u;
            u.id = b.id;
            u.password = b.password.empty() ? "123456" : b.password;
            u.level = levelFromInt(std::stoi(lv));
            u.enabled = true;
            c_.users.put(u);
            if (u.level == Level::Student) {
                Student s;
                s.id = b.id; s.name = util::trim(b.name); s.gender = b.gender; s.phone = b.phone;
                util::parseInt(b.grade, s.classInfo.grade);
                s.classInfo.className = util::trim(b.className);
                c_.students.put(s);
                Score sc; sc.id = b.id;
                c_.scores.ensure(b.id);
            } else {
                Teacher te;
                te.id = b.id; te.name = util::trim(b.name); te.gender = b.gender; te.phone = b.phone;
                parseClasses(b.classes, te.classes);
                c_.teachers.put(te);
            }
        }
        c_.users.save(paths::userFile());
        c_.students.save(paths::studentFile());
        c_.teachers.save(paths::teacherFile());
        c_.scores.save(paths::scoreFile());
        Table t = makeTable({"学号", "结果"});
        for (int i = 0; i < count; ++i) addRow(t, {items[i].id, "已创建"});
        return okOut("创建完成", std::move(t), "count=" + std::to_string(count));
    }

    // ---------- 批量删除 ----------
    Outcome deleteUsers(const AuthCtx&, const Request& req) {
        int count = 0;
        if (!util::parseInt(req.get("count"), count) || count <= 0)
            return failOut(Code::Invalid, "count 无效", "");
        auto ids = collectIds(req, count);
        std::vector<std::string> errors;
        for (int i = 0; i < count; ++i) {
            const std::string& id = ids[i];
            const User* u = c_.users.get(id);
            if (!u) { errors.push_back(id + ": 账号不存在"); continue; }
            if (u->level == Level::Admin) { errors.push_back(id + ": 管理员账号不可删除"); continue; }
        }
        if (!errors.empty()) return errorsOut(errors);

        for (const auto& id : ids) {
            c_.users.erase(id);
            c_.students.erase(id);
            c_.teachers.erase(id);
            c_.scores.erase(id);
        }
        persistAll();
        Table t = makeTable({"学号", "结果"});
        for (const auto& id : ids) addRow(t, {id, "已删除"});
        return okOut("删除完成", std::move(t), "count=" + std::to_string(count));
    }

    // ---------- 批量启停 ----------
    Outcome setEnabled(const AuthCtx&, const Request& req) {
        int count = 0;
        if (!util::parseInt(req.get("count"), count) || count <= 0)
            return failOut(Code::Invalid, "count 无效", "");
        auto items = collectBatch(req, count);
        std::vector<std::string> errors;
        std::vector<bool> wants(count, false);
        for (int i = 0; i < count; ++i) {
            const std::string& ev = items[i].enabled;
            if (ev != "1" && ev != "0" && ev != "true" && ev != "false") {
                errors.push_back(items[i].id + ": enabled 取值非法（应为 0/1）");
                continue;
            }
            bool want = (ev == "1" || ev == "true");
            wants[i] = want;
            const User* u = c_.users.get(items[i].id);
            if (!u) { errors.push_back(items[i].id + ": 账号不存在"); continue; }
            if (u->level == Level::Admin && !want)
                errors.push_back(items[i].id + ": 管理员账号不可停用");
        }
        if (!errors.empty()) return errorsOut(errors);

        for (int i = 0; i < count; ++i) {
            User* u = c_.users.get(items[i].id);
            u->enabled = wants[i];
        }
        c_.users.save(paths::userFile());
        Table t = makeTable({"学号", "结果"});
        for (const auto& b : items) addRow(t, {b.id, "已更新"});
        return okOut("更新完成", std::move(t), "count=" + std::to_string(count));
    }

    // ---------- 批量重置密码 ----------
    // 顶层 newPassword 为统一密码；若提供 r{i}.newPassword 则逐条覆盖（同样受 ≥6 位约束）。
    Outcome resetPassword(const AuthCtx&, const Request& req) {
        std::vector<std::string> ids;
        std::string topPwd = req.get("newPassword");

        if (req.get("id") == "*") {
            for (const User& u : c_.users.all())
                if (u.level != Level::Admin) ids.push_back(u.id);
        } else {
            int count = 0;
            if (!util::parseInt(req.get("count"), count) || count <= 0)
                return failOut(Code::Invalid, "count 无效", "");
            ids = collectIds(req, count);
        }

        // 计算每个账号的最终密码
        std::vector<std::string> pwds(ids.size());
        for (size_t i = 0; i < ids.size(); ++i) {
            std::string p = req.get("r" + std::to_string(i) + ".newPassword");
            if (p.empty()) p = topPwd;
            if (p.empty()) p = "123456";
            if (p.size() < 6) return failOut(Code::Invalid, "新密码至少 6 位", "id=" + ids[i]);
            pwds[i] = p;
        }
        for (const auto& id : ids) {
            const User* u = c_.users.get(id);
            if (!u) return failOut(Code::NotFound, id + ": 账号不存在", "id=" + id);
            if (u->level == Level::Admin) return failOut(Code::Denied, "不可重置管理员密码", "id=" + id);
        }
        for (size_t i = 0; i < ids.size(); ++i) c_.users.get(ids[i])->password = pwds[i];
        c_.users.save(paths::userFile());
        Table t = makeTable({"学号", "结果"});
        for (const auto& id : ids) addRow(t, {id, "密码已重置"});
        return okOut("重置完成", std::move(t), "count=" + std::to_string(ids.size()));
    }

    // ---------- 单条编辑个人信息 ----------
    Outcome editPerson(const AuthCtx&, const Request& req) {
        std::string id = req.get("id");
        if (id.empty()) return failOut(Code::Invalid, "缺少学号", "");
        const User* u = c_.users.get(id);
        if (!u) return failOut(Code::NotFound, "账号不存在", "id=" + id);
        if (u->level == Level::Admin) return failOut(Code::NotFound, "该账号无个人信息", "id=" + id);

        if (c_.students.get(id)) {
            if (req.has("classes")) return failOut(Code::Invalid, "学生无班级列表字段", "id=" + id);
            if (req.has("grade") != req.has("class"))
                return failOut(Code::Invalid, "年级和班级需成对出现", "id=" + id);
            Result e = validateCommon(req, id);
            if (!e.ok) return failOut(e.code, e.msg, "id=" + id);
            int g = 0;
            if (req.has("grade") && !util::parseInt(req.get("grade"), g))
                return failOut(Code::Invalid, "年级非法", "id=" + id);
            Student* ms = c_.students.get(id);
            if (req.has("name")) ms->name = util::trim(req.get("name"));
            if (req.has("gender")) ms->gender = req.get("gender");
            if (req.has("phone")) ms->phone = req.get("phone");
            if (req.has("grade")) { ms->classInfo.grade = g; ms->classInfo.className = util::trim(req.get("class")); }
            c_.students.save(paths::studentFile());
            Table t = makeTable({"id", "role", "name", "gender", "phone", "grade", "class", "classes"});
            addRow(t, {ms->id, "student", ms->name, ms->gender, ms->phone,
                       std::to_string(ms->classInfo.grade), ms->classInfo.className, ""});
            return okOut("已保存", std::move(t), joinQuery(req, {"id", "name", "gender", "phone", "grade", "class"}));
        }
        if (c_.teachers.get(id)) {
            if (req.has("grade") || req.has("class"))
                return failOut(Code::Invalid, "教师班级请用 classes 字段", "id=" + id);
            Result e = validateCommon(req, id);
            if (!e.ok) return failOut(e.code, e.msg, "id=" + id);
            Teacher* mt = c_.teachers.get(id);
            if (req.has("name")) mt->name = util::trim(req.get("name"));
            if (req.has("gender")) mt->gender = req.get("gender");
            if (req.has("phone")) mt->phone = req.get("phone");
            if (req.has("classes")) {
                mt->classes.clear();
                parseClasses(req.get("classes"), mt->classes);
            }
            c_.teachers.save(paths::teacherFile());
            std::vector<std::string> cs;
            for (const auto& cl : mt->classes) cs.push_back(std::to_string(cl.grade) + ":" + cl.className);
            Table t = makeTable({"id", "role", "name", "gender", "phone", "grade", "class", "classes"});
            addRow(t, {mt->id, "teacher", mt->name, mt->gender, mt->phone, "", "", util::join(cs, ";")});
            return okOut("已保存", std::move(t), joinQuery(req, {"id", "name", "gender", "phone", "classes"}));
        }
        return failOut(Code::NotFound, "无个人信息", "id=" + id);
    }

    // ---------- 批量编辑人员（原子）----------
    // 供前端多选批量调班/改资料，及语言助手一次封装“把整班调到 X 班”。
    // 参数：count, r{i}.id, r{i}.name?, r{i}.gender?, r{i}.phone?, r{i}.grade?, r{i}.class?, r{i}.classes?
    // 所有行先整体校验，任一失败整批不写。
    Outcome batchEditPerson(const AuthCtx&, const Request& req) {
        int count = 0;
        if (!util::parseInt(req.get("count"), count) || count <= 0)
            return failOut(Code::Invalid, "count 无效", "");
        auto items = collectBatch(req, count);

        std::set<std::string> seen;
        std::vector<std::string> errors;
        for (int i = 0; i < count; ++i) {
            const BatchItem& b = items[i];
            std::string tag = "r" + std::to_string(i) + "(" + b.id + "): ";
            if (b.id.empty()) { errors.push_back(tag + "学号为空"); continue; }
            if (seen.count(b.id)) { errors.push_back(tag + "批内学号重复"); continue; }
            seen.insert(b.id);
            const User* u = c_.users.get(b.id);
            if (!u) { errors.push_back(tag + "账号不存在"); continue; }
            if (u->level == Level::Admin) { errors.push_back(tag + "管理员无个人信息"); continue; }
            bool isStudent = c_.students.get(b.id) != nullptr;
            if (isStudent) {
                if (!b.classes.empty()) { errors.push_back(tag + "学生无班级列表字段"); continue; }
                if (!b.grade.empty() != !b.className.empty())
                    errors.push_back(tag + "年级和班级需成对出现");
                int g = 0;
                if (!b.grade.empty() && !util::parseInt(b.grade, g)) errors.push_back(tag + "年级非法");
            } else {
                if (!b.grade.empty() || !b.className.empty())
                    errors.push_back(tag + "教师班级请用 classes 字段");
            }
            if (!b.name.empty() && !validNameError(b.name).empty()) errors.push_back(tag + validNameError(b.name));
            if (!b.gender.empty() && !validGenderError(b.gender).empty()) errors.push_back(tag + validGenderError(b.gender));
            if (!b.phone.empty() && !validPhoneError(b.phone).empty()) errors.push_back(tag + validPhoneError(b.phone));
        }
        if (!errors.empty()) return errorsOut(errors);

        for (int i = 0; i < count; ++i) {
            const BatchItem& b = items[i];
            if (Student* s = c_.students.get(b.id)) {
                if (!b.name.empty()) s->name = util::trim(b.name);
                if (!b.gender.empty()) s->gender = b.gender;
                if (!b.phone.empty()) s->phone = b.phone;
                if (!b.grade.empty()) {
                    int g = 0; util::parseInt(b.grade, g);
                    s->classInfo.grade = g;
                    s->classInfo.className = util::trim(b.className);
                }
            } else if (Teacher* te = c_.teachers.get(b.id)) {
                if (!b.name.empty()) te->name = util::trim(b.name);
                if (!b.gender.empty()) te->gender = b.gender;
                if (!b.phone.empty()) te->phone = b.phone;
                if (!b.classes.empty()) { te->classes.clear(); parseClasses(b.classes, te->classes); }
            }
        }
        c_.students.save(paths::studentFile());
        c_.teachers.save(paths::teacherFile());
        Table t = makeTable({"学号", "结果"});
        for (int i = 0; i < count; ++i) addRow(t, {items[i].id, "已更新"});
        return okOut("批量更新完成", std::move(t), "count=" + std::to_string(count));
    }

    // ---------- 全量成绩 ----------
    Outcome setScore(const AuthCtx&, const Request& req) {
        std::string id = req.get("id");
        std::string subj = req.get("subject");
        double value = 0;
        if (id.empty() || subj.empty()) return failOut(Code::Invalid, "缺少学号或科目", "");
        if (!util::parseDouble(req.get("value"), value)) return failOut(Code::Invalid, "分数格式错误", "");
        if (!c_.students.exists(id)) return failOut(Code::NotFound, "学生不存在", "id=" + id);
        const Subject* s = c_.settings.get().find(subj);
        if (!s) return failOut(Code::Invalid, "无此科目", "subject=" + subj);
        if (value < s->min || value > s->max)
            return failOut(Code::Invalid, "分数超出区间", "id=" + id + " value=" + util::formatNumber(value, 2));
        Score& sc = c_.scores.ensure(id);
        if (ScoreItem* it = sc.find(subj)) it->value = value;
        else sc.items.push_back({subj, value});
        c_.scores.save(paths::scoreFile());
        return okOut("已录入", scoreTable(c_.settings.get(), &sc),
                     "id=" + id + " subject=" + subj + " value=" + util::formatNumber(value, 2));
    }

    Outcome delScore(const AuthCtx&, const Request& req) {
        std::string id = req.get("id");
        std::string subj = req.get("subject");
        if (id.empty() || subj.empty()) return failOut(Code::Invalid, "缺少学号或科目", "");
        if (!c_.students.exists(id)) return failOut(Code::NotFound, "学生不存在", "id=" + id);
        Score* sc = c_.scores.get(id);
        if (!sc || !sc->find(subj)) return failOut(Code::NotFound, "该生无此科目成绩", "id=" + id);
        auto& items = sc->items;
        items.erase(std::remove_if(items.begin(), items.end(),
                                   [&](const ScoreItem& it) { return it.subject == subj; }),
                    items.end());
        c_.scores.save(paths::scoreFile());
        return okOut("已删除", scoreTable(c_.settings.get(), sc), "id=" + id + " subject=" + subj);
    }

    Outcome setScoreSheet(const AuthCtx&, const Request& req) {
        std::string id = req.get("id");
        if (id.empty()) return failOut(Code::Invalid, "缺学号", "");
        if (!c_.students.exists(id)) return failOut(Code::NotFound, "学生不存在", "id=" + id);
        const Settings& st = c_.settings.get();
        // 先整体校验
        std::vector<std::pair<std::string, double>> pending;
        for (const auto& kv : req.params) {
            if (kv.first == "id") continue;
            const Subject* s = st.find(kv.first);
            if (!s) return failOut(Code::Invalid, "无此科目: " + kv.first, "id=" + id);
            double v = 0;
            if (!util::parseDouble(kv.second, v)) return failOut(Code::Invalid, kv.first + " 分数非法", "id=" + id);
            if (v < s->min || v > s->max) return failOut(Code::Invalid, kv.first + " 分数超区间", "id=" + id);
            pending.emplace_back(kv.first, v);
        }
        Score& sc = c_.scores.ensure(id);
        for (const auto& pv : pending) {
            if (ScoreItem* it = sc.find(pv.first)) it->value = pv.second;
            else sc.items.push_back({pv.first, pv.second});
        }
        c_.scores.save(paths::scoreFile());
        return okOut("已保存", scoreTable(st, &sc), "id=" + id + " n=" + std::to_string(pending.size()));
    }

    // ---------- 令牌配置 ----------
    Outcome setKey(const AuthCtx&, const Request& req) {
        std::string key = req.get("key");
        if (key.empty()) return failOut(Code::Invalid, "key 不能为空", "");
        c_.settings.get().key = key;
        c_.settings.save(paths::configFile());
        return okOut("密钥已更新，需重新登录", {}, "key-changed");
    }
    Outcome setTtl(const AuthCtx&, const Request& req) {
        long long ttl = 0;
        if (!util::parseLL(req.get("ttl"), ttl) || ttl <= 0)
            return failOut(Code::Invalid, "ttl 需为正整数", "");
        c_.settings.get().ttl = ttl;
        c_.settings.save(paths::configFile());
        return okOut("有效期已更新", {}, "ttl=" + std::to_string(ttl));
    }
    Outcome listSubjects(const AuthCtx&, const Request&) {
        Table t = makeTable({"科目", "min", "max", "credit"});
        for (const auto& s : c_.settings.get().subjects)
            addRow(t, {s.name, util::formatNumber(s.min, 2), util::formatNumber(s.max, 2),
                       util::formatNumber(s.credit, 2)});
        return okOut("", std::move(t), "");
    }

    // ---------- 科目 ----------
    Outcome addSubject(const AuthCtx&, const Request& req) {
        std::string name = util::trim(req.get("name"));
        std::string e = validSubjectNameError(name);
        if (!e.empty()) return failOut(Code::Invalid, e, "name=" + name);
        if (c_.settings.get().find(name)) return failOut(Code::Conflict, "科目已存在", "name=" + name);
        double mn = 0, mx = 100, cr = 1;
        if (req.has("min") && !util::parseDouble(req.get("min"), mn)) return failOut(Code::Invalid, "min 非法", "");
        if (req.has("max") && !util::parseDouble(req.get("max"), mx)) return failOut(Code::Invalid, "max 非法", "");
        if (req.has("credit") && !util::parseDouble(req.get("credit"), cr)) return failOut(Code::Invalid, "credit 非法", "");
        if (!(mn < mx)) return failOut(Code::Invalid, "min 必须小于 max", "");
        if (cr <= 0) return failOut(Code::Invalid, "credit 必须大于 0", "");
        c_.settings.get().subjects.push_back({name, mn, mx, cr});
        c_.settings.save(paths::configFile());
        return okOut("已新增科目", {}, "name=" + name);
    }

    Outcome editSubject(const AuthCtx&, const Request& req) {
        std::string name = util::trim(req.get("name"));
        if (name.empty()) return failOut(Code::Invalid, "缺科目名", "");
        Subject* s = nullptr;
        for (auto& sub : c_.settings.get().subjects) if (sub.name == name) s = &sub;
        if (!s) return failOut(Code::NotFound, "科目不存在", "name=" + name);
        double mn = s->min, mx = s->max, cr = s->credit;
        if (req.has("min") && !util::parseDouble(req.get("min"), mn)) return failOut(Code::Invalid, "min 非法", "");
        if (req.has("max") && !util::parseDouble(req.get("max"), mx)) return failOut(Code::Invalid, "max 非法", "");
        if (req.has("credit") && !util::parseDouble(req.get("credit"), cr)) return failOut(Code::Invalid, "credit 非法", "");
        if (!(mn < mx)) return failOut(Code::Invalid, "min 必须小于 max", "");
        if (cr <= 0) return failOut(Code::Invalid, "credit 必须大于 0", "");
        s->min = mn; s->max = mx; s->credit = cr;
        c_.settings.save(paths::configFile());
        // 钳制现有超限分数
        int clamped = 0;
        for (const auto& s2 : c_.students.all()) {
            Score* sc = c_.scores.get(s2.id);
            if (!sc) continue;
            for (auto& it : sc->items) {
                if (it.subject != name) continue;
                double before = it.value;
                if (it.value < mn) it.value = mn;
                if (it.value > mx) it.value = mx;
                if (it.value != before) ++clamped;
            }
        }
        if (clamped) c_.scores.save(paths::scoreFile());
        return okOut("已更新科目", {}, "name=" + name + " clamped=" + std::to_string(clamped));
    }

    Outcome delSubject(const AuthCtx&, const Request& req) {
        std::string name = util::trim(req.get("name"));
        if (name.empty()) return failOut(Code::Invalid, "缺科目名", "");
        auto& subs = c_.settings.get().subjects;
        auto it = std::find_if(subs.begin(), subs.end(), [&](const Subject& s) { return s.name == name; });
        if (it == subs.end()) return failOut(Code::NotFound, "科目不存在", "name=" + name);
        if (subs.size() <= 1) return failOut(Code::Conflict, "至少保留一个科目", "name=" + name);
        subs.erase(it);
        c_.settings.save(paths::configFile());
        int affected = 0;
        for (const auto& s2 : c_.students.all()) {
            Score* sc = c_.scores.get(s2.id);
            if (!sc) continue;
            auto& items = sc->items;
            size_t before = items.size();
            items.erase(std::remove_if(items.begin(), items.end(),
                                       [&](const ScoreItem& si) { return si.subject == name; }),
                        items.end());
            affected += static_cast<int>(before - items.size());
        }
        c_.scores.save(paths::scoreFile());
        return okOut("已删除科目", {}, "name=" + name + " removedScores=" + std::to_string(affected));
    }

    // ---------- 班级列表 ----------
    Outcome classList(const AuthCtx&, const Request&) {
        std::map<std::pair<int, std::string>, int> counts;
        for (const auto& s : c_.students.all()) {
            counts[{s.classInfo.grade, s.classInfo.className}]++;
        }
        Table t = makeTable({"年级", "班级", "人数"});
        for (const auto& kv : counts)
            addRow(t, {std::to_string(kv.first.first), kv.first.second, std::to_string(kv.second)});
        return okOut("", std::move(t), "");
    }

    // ---------- 日志 ----------
    // limit：只取最近的 N 条（默认 2000，上限 10000），避免日志文件过大时整读卡顿。
    Outcome logsQuery(const AuthCtx&, const Request& req) {
        int limit = 2000;
        if (req.has("limit") && !util::parseInt(req.get("limit"), limit)) limit = 2000;
        if (limit <= 0) limit = 2000;
        if (limit > 10000) limit = 10000;
        auto logs = c_.logs.loadTail(limit);
        std::string actor = req.get("actorId");
        std::string func = req.get("funcName");
        std::string from = req.get("from");
        std::string to = req.get("to");
        std::string result = req.get("result");
        std::string kw = req.get("keyword");
        Table t = makeTable({"时间", "账号", "身份", "操作", "结果", "详情"});
        for (const auto& e : logs) {
            if (!actor.empty() && e.actorId != actor) continue;
            if (!func.empty() && !util::containsCI(e.funcName, func)) continue;
            if (!from.empty() && e.time < from) continue;
            if (!to.empty() && e.time > to) continue;
            if (!result.empty()) {
                bool wantOk = (result == "OK");
                if (e.ok != wantOk) continue;
            }
            if (!kw.empty() && !util::containsCI(e.funcName, kw) && !util::containsCI(e.detail, kw)) continue;
            addRow(t, {e.time, e.actorId, levelName(e.level), e.funcName, e.ok ? "OK" : "FAIL", e.detail});
        }
        return okOut("", std::move(t), joinQuery(req, {"actorId", "funcName", "from", "to", "result", "keyword"}));
    }

    // 管理员补录用：列出某学生全部科目及已录分数（未录为空），按 Settings 科目顺序。
    Outcome studentScores(const AuthCtx&, const Request& req) {
        std::string target = req.get("id");
        if (target.empty()) return failOut(Code::Invalid, "缺少学号", "");
        if (!c_.students.exists(target)) return failOut(Code::NotFound, "学生不存在", "id=" + target);
        const Settings& st = c_.settings.get();
        const Score* sc = c_.scores.get(target);
        Table t = makeTable({"科目", "分数"});
        for (const auto& s : st.subjects) {
            const ScoreItem* it = sc ? sc->find(s.name) : nullptr;
            addRow(t, {s.name, it ? util::formatNumber(it->value, 2) : ""});
        }
        return okOut("", std::move(t), "target=" + target);
    }

    Outcome logsExport(const AuthCtx&, const Request& req) {
        Outcome q = logsQuery(AuthCtx{}, req);
        std::string path = expo::write("logs", "logs", expo::tableToLines(q.res.data));
        if (path.empty()) return failOut(Code::IO, "导出失败", "");
        Table t = makeTable({"路径"});
        addRow(t, {path});
        return okOut("已导出", std::move(t), "path=" + path);
    }

    Outcome logsClear(const AuthCtx& who, const Request& req) {
        // 清空全部日志，随后由网关写入本次 clear 的日志（保证“清日志”自身留痕）
        c_.logs.clear();
        (void)who;
        (void)req;
        return okOut("日志已清空", {}, "by=" + who.id);
    }

    // ---------- 备份 ----------
    Outcome backup(const AuthCtx&, const Request&) {
        paths::ensureDirs();
        std::string base = paths::kBackups + "/" + util::nowStamp();
        std::string dir = base;
        std::error_code ec;
        // 同一秒内多次备份：目录存在则加序号，避免覆盖前一份快照
        if (fs::exists(dir, ec)) {
            for (int i = 2; fs::exists(dir, ec); ++i) dir = base + "_" + std::to_string(i);
        }
        fs::create_directories(dir, ec);
        int n = 0;
        for (const auto& f : {paths::userFile(), paths::studentFile(), paths::teacherFile(),
                              paths::scoreFile(), paths::configFile()}) {
            std::error_code e2;
            if (fs::exists(f, e2)) {
                fs::copy_file(f, dir + "/" + fs::path(f).filename().string(),
                              fs::copy_options::overwrite_existing, ec);
                if (!ec) ++n;
            }
        }
        Table t = makeTable({"路径", "文件数"});
        addRow(t, {dir, std::to_string(n)});
        return okOut("备份完成", std::move(t), "dir=" + dir + " files=" + std::to_string(n));
    }

    Outcome backupList(const AuthCtx&, const Request&) {
        Table t = makeTable({"时间", "路径"});
        std::error_code ec;
        if (fs::exists(paths::kBackups, ec)) {
            std::vector<std::string> names;
            for (const auto& entry : fs::directory_iterator(paths::kBackups, ec))
                if (entry.is_directory()) names.push_back(entry.path().filename().string());
            std::sort(names.rbegin(), names.rend());
            for (const auto& n : names) addRow(t, {n, paths::kBackups + "/" + n});
        }
        return okOut("", std::move(t), "");
    }

    Outcome restore(const AuthCtx&, const Request& req) {
        std::string path = req.get("path");
        if (path.empty()) return failOut(Code::Invalid, "缺备份路径", "");
        std::error_code ec;
        if (!fs::exists(path, ec)) return failOut(Code::NotFound, "备份不存在", "path=" + path);

        // 校验：五个文件必须全部存在（缺任一即拒绝，避免恢复出不完整数据）
        for (const char* name : {"user.txt", "student.txt", "teacher.txt", "score.txt", "config.txt"}) {
            std::error_code e2;
            if (!fs::exists(path + "/" + name, e2))
                return failOut(Code::Invalid, std::string("备份缺少文件: ") + name, "path=" + path);
        }
        // 解析并校验（管理员恰好一条）
        UserRepo ucheck;
        ucheck.load(path + "/user.txt");
        int adminCount = 0;
        for (const auto& u : ucheck.all()) if (u.level == Level::Admin) ++adminCount;
        if (adminCount != 1) return failOut(Code::Conflict, "备份数据管理员数量异常，拒绝恢复", "");
        // 先快照当前
        Outcome snap = backup(AuthCtx{}, Request{});
        (void)snap;

        // 写回
        for (const auto& f : {"user.txt", "student.txt", "teacher.txt", "score.txt", "config.txt"}) {
            std::error_code e2;
            fs::copy_file(path + "/" + f, paths::kData + "/" + f, fs::copy_options::overwrite_existing, ec);
        }
        if (c_.reloadFromDisk) c_.reloadFromDisk();
        return okOut("已恢复，请重新登录", {}, "path=" + path);
    }

private:
    static std::vector<BatchItem> collectBatch(const Request& req, int count) {
        std::vector<BatchItem> v(count);
        for (int i = 0; i < count; ++i) {
            std::string p = "r" + std::to_string(i) + ".";
            BatchItem& b = v[i];
            b.id = req.get(p + "id");
            b.name = req.get(p + "name");
            b.gender = req.get(p + "gender");
            b.phone = req.get(p + "phone");
            b.grade = req.get(p + "grade");
            b.className = req.get(p + "class");
            b.classes = req.get(p + "classes");
            b.password = req.get(p + "password");
            b.enabled = req.get(p + "enabled");
            b.level = req.get(p + "level");
        }
        return v;
    }
    static std::vector<std::string> collectIds(const Request& req, int count) {
        std::vector<std::string> v;
        for (int i = 0; i < count; ++i) v.push_back(req.get("r" + std::to_string(i) + ".id"));
        return v;
    }
    static Outcome errorsOut(const std::vector<std::string>& errors) {
        Table t = makeTable({"错误"});
        for (const auto& e : errors) addRow(t, {e});
        return Outcome{Result::make(Code::Invalid, "校验未通过，未写入任何数据", std::move(t)),
                       "errors=" + std::to_string(errors.size())};
    }
    static Result validateCommon(const Request& req, const std::string& id) {
        if (req.has("name")) {
            std::string e = validNameError(req.get("name"));
            if (!e.empty()) return Result::invalid(e);
        }
        if (req.has("gender")) {
            std::string e = validGenderError(req.get("gender"));
            if (!e.empty()) return Result::invalid(e);
        }
        if (req.has("phone")) {
            std::string e = validPhoneError(req.get("phone"));
            if (!e.empty()) return Result::invalid(e);
        }
        (void)id;
        return Result::makeOk();
    }
    static void parseClasses(const std::string& spec, std::vector<Class>& out) {
        if (util::trim(spec).empty()) return;
        for (const auto& piece : util::split(spec, ';', false)) {
            auto gp = util::split(piece, ':', false);
            if (gp.size() != 2) continue;
            Class c;
            if (!util::parseInt(util::trim(gp[0]), c.grade)) continue;
            c.className = util::trim(gp[1]);
            if (c.className.empty()) continue;
            out.push_back(c);
        }
    }
    void persistAll() {
        c_.users.save(paths::userFile());
        c_.students.save(paths::studentFile());
        c_.teachers.save(paths::teacherFile());
        c_.scores.save(paths::scoreFile());
    }

    ServiceContext& c_;
};

}  // namespace sm::biz
