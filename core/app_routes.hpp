// app_routes.hpp — 动作注册表。在 App 类定义之后 include。
#pragma once

#include "app.hpp"

namespace sm {

inline void App::buildRoutes() {
    using biz::Outcome;
    using biz::SessionService;
    using biz::ProfileService;
    using biz::ScoreService;
    using biz::StudentService;
    using biz::TeacherService;
    using biz::AdminService;

    auto S = [this]() { return SessionService(ctx_); };
    auto P = [this]() { return ProfileService(ctx_); };
    auto SC = [this]() { return ScoreService(ctx_); };
    auto ST = [this]() { return StudentService(ctx_); };
    auto T = [this]() { return TeacherService(ctx_); };
    auto A = [this]() { return AdminService(ctx_); };

    // ---- 会话 ----
    reg("session.loginRecords", Level::Student, "查看本人登录记录", {}, [S](const AuthCtx& w, const Request&) -> Outcome {
        auto s = S(); return s.loginRecords(w);
    });
    reg("session.changePassword", Level::Student, "修改本人密码", {"oldPassword", "newPassword"}, [S](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = S(); return s.changePassword(w, r.get("oldPassword"), r.get("newPassword"));
    });

    // ---- 个人信息 / 成绩 / 学情 ----
    reg("person.info", Level::Student, "查看个人信息", {"id?"}, [P](const AuthCtx& w, const Request& r) -> Outcome {
        auto p = P(); return p.info(w, r);
    });
    reg("score.view", Level::Student, "查看成绩", {"id?"}, [SC](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = SC(); return s.view(w, r);
    });
    reg("stats.personal", Level::Student, "个人学情与排名", {"id?"}, [SC](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = SC(); return s.personal(w, r);
    });
    reg("stats.distribution", Level::Student, "班级分数段分布（可按科目）", {"grade", "class", "subject?"}, [SC](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = SC(); return s.distribution(w, r);
    });

    // ---- 学生 ----
    reg("student.export", Level::Student, "导出个人成绩报表", {"subject?"}, [ST](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = ST(); return s.exportReport(w, r);
    });

    // ---- 教师 ----
    reg("teacher.students", Level::Teacher, "本班学生列表/检索", {"grade", "class", "keyword?"}, [T](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = T(); return s.listStudents(w, r);
    });
    reg("teacher.editStudent", Level::Teacher, "编辑本班学生信息", {"id", "name?", "gender?", "phone?"}, [T](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = T(); return s.editStudent(w, r);
    });
    reg("teacher.setScore", Level::Teacher, "录入/修改本班成绩", {"id", "subject", "value"}, [T](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = T(); return s.setScore(w, r);
    });
    reg("teacher.delScore", Level::Teacher, "删除本班学生某科成绩", {"id", "subject"}, [T](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = T(); return s.delScore(w, r);
    });
    reg("teacher.ranking", Level::Teacher, "本班排名", {"grade", "class", "subject?", "order?"}, [T](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = T(); return s.ranking(w, r);
    });
    reg("teacher.stats", Level::Teacher, "本班各科统计", {"grade", "class"}, [T](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = T(); return s.stats(w, r);
    });
    reg("teacher.export", Level::Teacher, "导出本班数据", {"grade", "class", "kind"}, [T](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = T(); return s.exportData(w, r);
    });
    reg("teacher.import", Level::Teacher, "批量导入本班成绩", {"grade", "class", "file"}, [T](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = T(); return s.importScores(w, r);
    });

    // ---- 管理员：账号 ----
    reg("admin.listUsers", Level::Admin, "账号列表", {"level?", "keyword?", "enabled?"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.listUsers(w, r);
    });
    reg("admin.createUsers", Level::Admin, "批量创建学生/教师账号", {"count", "r{i}.*"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.createUsers(w, r);
    });
    reg("admin.deleteUsers", Level::Admin, "批量删除账号", {"count", "r{i}.id"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.deleteUsers(w, r);
    });
    reg("admin.setEnabled", Level::Admin, "批量启停账号", {"count", "r{i}.id", "r{i}.enabled"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.setEnabled(w, r);
    });
    reg("admin.resetPassword", Level::Admin, "批量重置密码", {"count", "r{i}.id", "newPassword?"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.resetPassword(w, r);
    });
    reg("admin.editPerson", Level::Admin, "编辑学生/教师信息", {"id", "name?", "gender?", "phone?", "grade?", "class?", "classes?"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.editPerson(w, r);
    });
    reg("admin.batchEditPerson", Level::Admin, "批量编辑学生/教师信息（原子）", {"count", "r{i}.id", "r{i}.name?", "r{i}.gender?", "r{i}.phone?", "r{i}.grade?", "r{i}.class?", "r{i}.classes?"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.batchEditPerson(w, r);
    });
    reg("admin.roster", Level::Admin, "全量数据总览（学生/教师/成绩摘要）", {"level?", "keyword?"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.roster(w, r);
    });

    // ---- 管理员：成绩 ----
    reg("admin.studentScores", Level::Admin, "列出某学生全部科目及分数（未录为空，供补录）", {"id"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.studentScores(w, r);
    });
    reg("admin.setScore", Level::Admin, "修改任意学生成绩", {"id", "subject", "value"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.setScore(w, r);
    });
    reg("admin.delScore", Level::Admin, "删除任意学生某科成绩", {"id", "subject"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.delScore(w, r);
    });
    reg("admin.setScoreSheet", Level::Admin, "整份修改某学生多科成绩", {"id", "科目=分数..."}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.setScoreSheet(w, r);
    });

    // ---- 管理员：配置 ----
    reg("admin.setKey", Level::Admin, "更换令牌密钥", {"key"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.setKey(w, r);
    });
    reg("admin.setTtl", Level::Admin, "设置令牌有效期", {"ttl"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.setTtl(w, r);
    });
    reg("admin.subject.add", Level::Admin, "新增科目", {"name", "min?", "max?", "credit?"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.addSubject(w, r);
    });
    reg("admin.subject.edit", Level::Admin, "修改科目上下限/学分", {"name", "min?", "max?", "credit?"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.editSubject(w, r);
    });
    reg("admin.subject.del", Level::Admin, "删除科目（含全部成绩）", {"name"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.delSubject(w, r);
    });
    reg("admin.subject.list", Level::Admin, "科目配置列表", {}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.listSubjects(w, r);
    });
    reg("admin.classList", Level::Admin, "班级列表", {}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.classList(w, r);
    });

    // ---- 管理员：日志 ----
    reg("admin.logs.query", Level::Admin, "检索日志（最近 N 条）", {"actorId?", "funcName?", "from?", "to?", "result?", "keyword?", "limit?"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.logsQuery(w, r);
    });
    reg("admin.logs.export", Level::Admin, "导出日志", {}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.logsExport(w, r);
    });
    reg("admin.logs.clear", Level::Admin, "清空日志", {}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.logsClear(w, r);
    });

    // ---- 管理员：备份 ----
    reg("admin.backup", Level::Admin, "备份数据", {}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.backup(w, r);
    });
    reg("admin.backupList", Level::Admin, "备份列表", {}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.backupList(w, r);
    });
    reg("admin.restore", Level::Admin, "恢复备份", {"path"}, [A](const AuthCtx& w, const Request& r) -> Outcome {
        auto s = A(); return s.restore(w, r);
    });

    // ---- 通用 ----
    reg("system.actions", Level::Student, "列出可用动作", {}, nullptr);
}

}  // namespace sm
