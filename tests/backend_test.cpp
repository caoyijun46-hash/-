// backend_test.cpp — 端到端黑盒测试：只通过 sm::App 的 login / dispatch 驱动。
//
// 设计约束：
//   * 只 include "core/app.hpp"（外加标准库）。
//   * 全部文件 IO 发生在独立沙箱目录 .tmp/backend_test_sandbox/ 下；每个用例开跑前
//     重建 data/、backups/、exports/ 与种子数据，绝不污染仓库 data/。
//   * 断言输出 文件:行号；每个用例打印 PASS/FAIL；末尾汇总，失败返回非零退出码。
//   * 暴露 core bug 的用例以 KNOWN 标记，断言保持严格（不放宽）。

#include "core/app.hpp"

#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;

// ============================ 断言与用例框架 ============================

namespace {

int g_checkTotal = 0;
int g_checkFailed = 0;
int g_caseTotal = 0;
int g_casePassed = 0;
int g_caseFailed = 0;
int g_knownReproduced = 0;
int g_knownUnexpected = 0;

void failAt(const char* file, int line, const std::string& detail) {
    ++g_checkFailed;
    std::printf("    FAIL %s:%d: %s\n", file, line, detail.c_str());
}

bool check(bool cond, const char* expr, const char* file, int line) {
    ++g_checkTotal;
    if (!cond) failAt(file, line, std::string("CHECK(") + expr + ")");
    return cond;
}

bool checkCode(const sm::Result& r, sm::Code expected, const char* expr, const char* file,
               int line) {
    ++g_checkTotal;
    const bool ok = (r.code == expected);
    if (!ok) {
        failAt(file, line, std::string("CHECK_CODE(") + expr + ") expected " +
                               sm::codeName(expected) + " got " + sm::codeName(r.code) +
                               " msg=[" + r.msg + "]");
    }
    return ok;
}

bool checkAuthCode(const sm::AuthResult& r, sm::Code expected, const char* expr,
                   const char* file, int line) {
    ++g_checkTotal;
    const bool ok = (r.code == expected);
    if (!ok) {
        failAt(file, line, std::string("CHECK_AUTH_CODE(") + expr + ") expected " +
                               sm::codeName(expected) + " got " + sm::codeName(r.code) +
                               " msg=[" + r.msg + "]");
    }
    return ok;
}

bool checkMsgContains(const sm::Result& r, const std::string& needle, const char* expr,
                      const char* file, int line) {
    ++g_checkTotal;
    const bool ok = r.msg.find(needle) != std::string::npos;
    if (!ok) {
        failAt(file, line, std::string("CHECK_MSG(") + expr + ") expected sub-string [" +
                               needle + "] in msg=[" + r.msg + "]");
    }
    return ok;
}

#define CHECK(cond) check((cond), #cond, __FILE__, __LINE__)
#define CHECK_CODE(r, c) checkCode((r), (c), #r, __FILE__, __LINE__)
#define CHECK_AUTH_CODE(r, c) checkAuthCode((r), (c), #r, __FILE__, __LINE__)
#define CHECK_MSG(r, s) checkMsgContains((r), (s), #r, __FILE__, __LINE__)

using CaseFn = std::function<void()>;

void runCase(const std::string& name, const CaseFn& fn) {
    ++g_caseTotal;
    const int before = g_checkFailed;
    std::printf("[CASE] %s\n", name.c_str());
    try {
        fn();
    } catch (const std::exception& e) {
        failAt(__FILE__, __LINE__, std::string("uncaught exception: ") + e.what());
    } catch (...) {
        failAt(__FILE__, __LINE__, "uncaught unknown exception");
    }
    if (g_checkFailed == before) {
        ++g_casePassed;
        std::printf("  PASS %s\n", name.c_str());
    } else {
        ++g_caseFailed;
        std::printf("  FAIL %s\n", name.c_str());
    }
}

// KNOWN：已知 core 缺陷的复现用例。断言不变；若缺陷仍在则记 KNOWN（不计失败），
// 若不再复现则提示 STALE（缺陷可能已修复，需要更新用例）。
void runKnown(const std::string& name, const std::string& bugRef, const CaseFn& fn) {
    ++g_caseTotal;
    const int before = g_checkFailed;
    std::printf("[KNOWN] %s  (%s)\n", name.c_str(), bugRef.c_str());
    try {
        fn();
    } catch (const std::exception& e) {
        failAt(__FILE__, __LINE__, std::string("uncaught exception: ") + e.what());
    } catch (...) {
        failAt(__FILE__, __LINE__, "uncaught unknown exception");
    }
    if (g_checkFailed > before) {
        ++g_casePassed;
        ++g_knownReproduced;
        std::printf("  KNOWN %s (bug reproduced, assertions kept strict)\n", name.c_str());
    } else {
        ++g_casePassed;
        ++g_knownUnexpected;
        std::printf("  KNOWN-STALE %s (no longer reproduces; bug may be fixed, update test)\n",
                    name.c_str());
    }
}

// ============================ 沙箱与种子数据 ============================

fs::path executablePath() {
#ifdef _WIN32
    wchar_t buf[4096];
    const DWORD n = GetModuleFileNameW(nullptr, buf, 4096);
    if (n > 0 && n < 4096) return fs::path(std::wstring(buf, n));
#else
    std::error_code ec;
    const fs::path p = fs::read_symlink("/proc/self/exe", ec);
    if (!ec) return p;
#endif
    return fs::current_path();
}

fs::path g_sandbox;

void writeFile(const fs::path& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
}

void resetSandbox() {
    std::error_code ec;
    fs::remove_all(g_sandbox / "data", ec);
    fs::remove_all(g_sandbox / "backups", ec);
    fs::remove_all(g_sandbox / "exports", ec);
    fs::create_directories(g_sandbox / "data", ec);
    fs::create_directories(g_sandbox / "backups", ec);
    fs::create_directories(g_sandbox / "exports", ec);

    // 种子：唯一管理员 A001；教师 T001/T002/T003；学生 S001..S005；S900/T900 为禁用账号。
    // 不写 data/log.txt —— 保证每个用例的登录记录从空日志开始。
    writeFile(g_sandbox / "data/user.txt",
              "A001|admin123|3|1\n"
              "T001|123456|2|1\n"
              "T002|123456|2|1\n"
              "T003|123456|2|1\n"
              "T900|123456|2|0\n"
              "S001|123456|1|1\n"
              "S002|123456|1|1\n"
              "S003|123456|1|1\n"
              "S004|123456|1|1\n"
              "S005|123456|1|1\n"
              "S900|123456|1|0\n");
    writeFile(g_sandbox / "data/student.txt",
              "S001|张三|男|13800000001|2023|1\n"
              "S002|李四|女|13800000002|2023|1\n"
              "S003|王五|男|13800000003|2023|1\n"
              "S004|赵六|女|13800000004|2023|1\n"
              "S005|钱七|男|13800000005|2023|2\n"
              "S900|孙八|男|13800000006|2023|3\n");
    writeFile(g_sandbox / "data/teacher.txt",
              "T001|王老师|男|13900000001|2023:1\n"
              "T002|李老师|女|13900000002|2023:1;2023:2\n"
              "T003|周老师|男|13900000003|2023:2\n"
              "T900|吴老师|女|13900000004|2023:1\n");
    writeFile(g_sandbox / "data/score.txt",
              "S001|语文:88,数学:92,英语:79\n"
              "S002|语文:72,数学:65,英语:81\n"
              "S003|语文:95,数学:98,英语:90\n"
              "S004|语文:58,数学:61,英语:47\n"
              "S005|语文:80,数学:76,英语:84\n"
              "S900|语文:66,数学:77,英语:88\n");
    writeFile(g_sandbox / "data/config.txt",
              "语文|0|100|3\n"
              "数学|0|100|4\n"
              "英语|0|100|2\n"
              "key=campus-secret-2024\n"
              "ttl=1800\n");
}

// ============================ 调用与取值助手 ============================

sm::Request makeReq(const std::string& action,
                    std::initializer_list<std::pair<std::string, std::string>> params = {}) {
    sm::Request r;
    r.action = action;
    for (const auto& kv : params) r.params[kv.first] = kv.second;
    return r;
}

sm::Result call(sm::App& app, const std::string& token, const std::string& action,
                std::initializer_list<std::pair<std::string, std::string>> params = {}) {
    return app.dispatch(token, makeReq(action, params));
}

std::string cell(const sm::Result& r, size_t row, size_t col) {
    if (row >= r.data.size() || col >= r.data[row].size()) return "<out-of-range>";
    return r.data[row][col];
}

// 在 data 中按第 0 列精确查找，返回行号；找不到返回 0（表头）。
size_t findRow(const sm::Result& r, const std::string& key0, size_t col = 0) {
    for (size_t i = 1; i < r.data.size(); ++i)
        if (col < r.data[i].size() && r.data[i][col] == key0) return i;
    return 0;
}

std::string passwordOf(const std::string& id) {
    std::ifstream in(g_sandbox / "data/user.txt", std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto p1 = line.find('|');
        if (p1 == std::string::npos) continue;
        if (line.substr(0, p1) == id) {
            const auto p2 = line.find('|', p1 + 1);
            if (p2 == std::string::npos) return "";
            return line.substr(p1 + 1, p2 - p1 - 1);
        }
    }
    return "";
}

bool fileExists(const std::string& path) {
    std::error_code ec;
    return fs::exists(fs::path(path), ec);
}

}  // namespace

// ============================ 会话 / 登录 ============================

namespace {

bool tableContains(const sm::Table& t, const std::string& value, size_t col = 0) {
    for (size_t i = 0; i < t.size(); ++i)
        if (col < t[i].size() && t[i][col] == value) return true;
    return false;
}

}  // namespace

void caseLoginOutcomes() {
    sm::App app;
    CHECK(app.loadAll());

    auto okLogin = app.login("S001", "123456");
    CHECK_AUTH_CODE(okLogin, sm::Code::OK);
    CHECK(okLogin.ok);
    CHECK(!okLogin.token.empty());

    auto wrongPwd = app.login("S001", "bad-password");
    CHECK_AUTH_CODE(wrongPwd, sm::Code::Invalid);  // 密码错 ≠ 不存在

    auto missing = app.login("NOPE", "123456");
    CHECK_AUTH_CODE(missing, sm::Code::NotFound);

    auto disabled = app.login("S900", "123456");
    CHECK_AUTH_CODE(disabled, sm::Code::Denied);

    // 三类失败的 code 必须两两不同，便于前端区分
    CHECK(wrongPwd.code != missing.code);
    CHECK(wrongPwd.code != disabled.code);
    CHECK(missing.code != disabled.code);
}

void caseLoginRecords() {
    sm::App app;
    CHECK(app.loadAll());
    auto first = app.login("S001", "123456");
    CHECK(first.ok);
    auto failed = app.login("S001", "wrong");
    CHECK(!failed.ok);

    auto token = first.token;
    auto records = call(app, token, "session.loginRecords");
    CHECK_CODE(records, sm::Code::OK);
    // 表头 + 仅成功的那一次登录
    CHECK(records.data.size() == 2);
    CHECK(cell(records, 0, 0) == "时间");
    CHECK(cell(records, 0, 1) == "身份");
    if (records.data.size() >= 2) CHECK(cell(records, 1, 1) == "学生");
}

void caseTokenRejected() {
    sm::App app;
    CHECK(app.loadAll());

    auto login = app.login("S001", "123456");
    CHECK(login.ok);
    std::string token = login.token;

    // 篡改：改掉 base64 中的一个字符
    std::string tampered = token;
    if (!tampered.empty()) {
        tampered[0] = (tampered[0] == 'A') ? 'B' : 'A';
    }
    if (tampered != token) {
        auto r = app.dispatch(tampered, makeReq("person.info"));
        CHECK_CODE(r, sm::Code::Denied);
        CHECK_MSG(r, "令牌");
    }
    // 合法编码但内部签名被改：解码后翻转末位字符再编码
    {
        std::string raw;
        CHECK(sm::util::base64Decode(token, raw));
        if (!raw.empty()) raw.back() = (raw.back() == '0') ? '1' : '0';
        auto sigBroken = app.dispatch(sm::util::base64Encode(raw), makeReq("person.info"));
        CHECK_CODE(sigBroken, sm::Code::Denied);
    }
    // 空令牌
    CHECK_CODE(app.dispatch("", makeReq("person.info")), sm::Code::Denied);
    // 垃圾令牌
    CHECK_CODE(app.dispatch("not-a-token!!", makeReq("person.info")), sm::Code::Denied);

    // 过期令牌：用当前 key 手工签一个 expireAt 已过去的令牌（经网关校验）
    const std::string key = app.settings().get().key;
    const std::string expired = sm::token::issue("S001", sm::Level::Student, -100, key);
    auto expiredRes = app.dispatch(expired, makeReq("person.info"));
    CHECK_CODE(expiredRes, sm::Code::Denied);
    CHECK_MSG(expiredRes, "过期");
}

void caseChangePassword() {
    sm::App app;
    CHECK(app.loadAll());
    auto login = app.login("S001", "123456");
    CHECK(login.ok);
    const std::string token = login.token;

    auto wrongOld = call(app, token, "session.changePassword",
                         {{"oldPassword", "nope"}, {"newPassword", "abcdef"}});
    CHECK_CODE(wrongOld, sm::Code::Invalid);

    auto shortNew = call(app, token, "session.changePassword",
                         {{"oldPassword", "123456"}, {"newPassword", "12345"}});
    CHECK_CODE(shortNew, sm::Code::Invalid);

    auto changed = call(app, token, "session.changePassword",
                        {{"oldPassword", "123456"}, {"newPassword", "abcdef"}});
    CHECK_CODE(changed, sm::Code::OK);
    CHECK(!app.login("S001", "123456").ok);
    CHECK(app.login("S001", "abcdef").ok);
    // 普通用户不得改他人密码：无此接口（id 参数被忽略，只改自己）
    auto again = call(app, token, "session.changePassword",
                      {{"oldPassword", "abcdef"}, {"newPassword", "abcdef1"}});
    CHECK_CODE(again, sm::Code::OK);
    CHECK(app.login("S001", "abcdef1").ok);
}

// ============================ 权限 ============================

void casePermissionMatrix() {
    sm::App app;
    CHECK(app.loadAll());
    auto stu = app.login("S001", "123456");
    auto tea = app.login("T001", "123456");  // 只带 2023:1
    auto adm = app.login("A001", "admin123");
    CHECK(stu.ok);
    CHECK(tea.ok);
    CHECK(adm.ok);

    // 学生查别人信息 / 成绩 / 学情 → 拒绝
    CHECK_CODE(call(app, stu.token, "person.info", {{"id", "S002"}}), sm::Code::Denied);
    CHECK_CODE(call(app, stu.token, "score.view", {{"id", "S002"}}), sm::Code::Denied);
    CHECK_CODE(call(app, stu.token, "stats.personal", {{"id", "S002"}}), sm::Code::Denied);

    // 教师查非本班学生（S005 在 2023:2）→ 拒绝
    CHECK_CODE(call(app, tea.token, "person.info", {{"id", "S005"}}), sm::Code::Denied);
    CHECK_CODE(call(app, tea.token, "score.view", {{"id", "S005"}}), sm::Code::Denied);
    CHECK_CODE(call(app, tea.token, "teacher.editStudent",
                    {{"id", "S005"}, {"name", "篡改"}}),
               sm::Code::Denied);

    // 学生调用 teacher.* / admin.* → 权限不足
    CHECK_CODE(call(app, stu.token, "teacher.students",
                    {{"grade", "2023"}, {"class", "1"}}),
               sm::Code::Denied);
    CHECK_CODE(call(app, stu.token, "teacher.setScore",
                    {{"id", "S001"}, {"subject", "语文"}, {"value", "100"}}),
               sm::Code::Denied);
    CHECK_CODE(call(app, stu.token, "admin.listUsers"), sm::Code::Denied);

    // 教师调用 admin.* → 权限不足
    CHECK_CODE(call(app, tea.token, "admin.listUsers"), sm::Code::Denied);
    CHECK_CODE(call(app, tea.token, "admin.subject.list"), sm::Code::Denied);

    // 教师访问非本人所带班级的班级级接口 → 拒绝
    CHECK_CODE(call(app, tea.token, "teacher.students",
                    {{"grade", "2023"}, {"class", "2"}}),
               sm::Code::Denied);
    CHECK_CODE(call(app, tea.token, "teacher.ranking",
                    {{"grade", "2023"}, {"class", "2"}}),
               sm::Code::Denied);

    // 未知动作 / 缺参数
    CHECK_CODE(call(app, adm.token, "no.such.action"), sm::Code::Invalid);
    CHECK_CODE(call(app, tea.token, "teacher.students", {{"grade", "2023"}}),
               sm::Code::Invalid);

    // 管理员可以跨班/任意
    CHECK_CODE(call(app, adm.token, "person.info", {{"id", "S005"}}), sm::Code::OK);
    CHECK_CODE(call(app, adm.token, "score.view", {{"id", "S005"}}), sm::Code::OK);
}

// ============================ person.info / score.view ============================

void casePersonInfo() {
    sm::App app;
    CHECK(app.loadAll());
    auto stu = app.login("S001", "123456");
    auto tea = app.login("T001", "123456");
    auto adm = app.login("A001", "admin123");
    CHECK(stu.ok && tea.ok && adm.ok);

    auto self = call(app, stu.token, "person.info");
    CHECK_CODE(self, sm::Code::OK);
    CHECK(cell(self, findRow(self, "id"), 1) == "S001");
    CHECK(cell(self, findRow(self, "role"), 1) == "student");
    CHECK(cell(self, findRow(self, "class"), 1) == "1");

    auto teacherSelf = call(app, tea.token, "person.info");
    CHECK_CODE(teacherSelf, sm::Code::OK);
    CHECK(cell(teacherSelf, findRow(teacherSelf, "role"), 1) == "teacher");

    auto teacherSeeClass = call(app, tea.token, "person.info", {{"id", "S002"}});
    CHECK_CODE(teacherSeeClass, sm::Code::OK);
    CHECK(cell(teacherSeeClass, findRow(teacherSeeClass, "name"), 1) == "李四");

    auto adminSeeTeacher = call(app, adm.token, "person.info", {{"id", "T001"}});
    CHECK_CODE(adminSeeTeacher, sm::Code::OK);
    CHECK(cell(adminSeeTeacher, findRow(adminSeeTeacher, "role"), 1) == "teacher");

    // 管理员账号无 Person（DESIGN 1：管理员只有 User）
    auto adminOnAdmin = call(app, adm.token, "person.info", {{"id", "A001"}});
    CHECK_CODE(adminOnAdmin, sm::Code::NotFound);
}

void caseScoreView() {
    sm::App app;
    CHECK(app.loadAll());
    auto stu = app.login("S001", "123456");
    auto tea = app.login("T001", "123456");
    auto adm = app.login("A001", "admin123");
    CHECK(stu.ok && tea.ok && adm.ok);

    auto self = call(app, stu.token, "score.view");
    CHECK_CODE(self, sm::Code::OK);
    CHECK(self.data.size() == 6);  // 表头 + 3 科 + 总分 + 平均
    CHECK(cell(self, findRow(self, "语文"), 1) == "88");
    CHECK(cell(self, findRow(self, "总分"), 1) == "259");
    CHECK(cell(self, findRow(self, "平均"), 1) == "86.33");

    // 未录科目显示 "-"，且总分/平均只统计已录科目
    auto add = call(app, adm.token, "admin.subject.add",
                    {{"name", "物理"}, {"min", "0"}, {"max", "100"}, {"credit", "2"}});
    CHECK_CODE(add, sm::Code::OK);
    auto withNew = call(app, stu.token, "score.view");
    CHECK_CODE(withNew, sm::Code::OK);
    CHECK(cell(withNew, findRow(withNew, "物理"), 1) == "-");
    CHECK(cell(withNew, findRow(withNew, "总分"), 1) == "259");

    // 全科未录：总分/平均都是 "-"
    auto created = call(app, adm.token, "admin.createUsers",
                        {{"count", "1"},
                         {"r0.id", "S100"},
                         {"r0.name", "新生"},
                         {"r0.gender", "男"},
                         {"r0.phone", "13800000100"},
                         {"r0.grade", "2024"},
                         {"r0.class", "1"}});
    CHECK_CODE(created, sm::Code::OK);
    auto empty = call(app, adm.token, "score.view", {{"id", "S100"}});
    CHECK_CODE(empty, sm::Code::OK);
    CHECK(cell(empty, findRow(empty, "语文"), 1) == "-");
    CHECK(cell(empty, findRow(empty, "总分"), 1) == "-");
    CHECK(cell(empty, findRow(empty, "平均"), 1) == "-");

    // 教师看本班 OK，非学生目标 → NOT_FOUND
    CHECK_CODE(call(app, tea.token, "score.view", {{"id", "S003"}}), sm::Code::OK);
    CHECK_CODE(call(app, tea.token, "score.view", {{"id", "T002"}}), sm::Code::NotFound);
    // 管理员任意学生
    CHECK_CODE(call(app, adm.token, "score.view", {{"id", "S004"}}), sm::Code::OK);

    // 学生把科目筛选传入 score.view 不影响权限：默认只读本人
    auto otherStu = call(app, stu.token, "score.view", {{"id", "S001"}});
    CHECK_CODE(otherStu, sm::Code::OK);
}

// ============================ stats.personal / stats.distribution ============================

void caseStatsPersonal() {
    sm::App app;
    CHECK(app.loadAll());
    auto stu = app.login("S001", "123456");
    auto tea = app.login("T001", "123456");
    CHECK(stu.ok && tea.ok);

    auto p = call(app, stu.token, "stats.personal");
    CHECK_CODE(p, sm::Code::OK);
    CHECK(cell(p, 0, 0) == "统计项");
    CHECK(cell(p, 0, 2) == "班级排名");
    CHECK(cell(p, 0, 3) == "班级人数");

    // 绩点 = (3.8*3 + 4.2*4 + 2.9*2) / 9 = 3.78
    size_t gpa = findRow(p, "绩点");
    CHECK(gpa != 0);
    CHECK(cell(p, gpa, 1) == "3.78");
    CHECK(cell(p, gpa, 3) == "4");  // 班内 4 人（S900 在 2023:3）

    size_t total = findRow(p, "总分");
    CHECK(total != 0);
    CHECK(cell(p, total, 1) == "259");
    CHECK(cell(p, total, 2) == "2");  // S003 283 > 259

    size_t avg = findRow(p, "平均");
    CHECK(avg != 0);
    CHECK(cell(p, avg, 1) == "86.33");
    CHECK(cell(p, avg, 2) == "2");

    size_t chinese = findRow(p, "语文");
    CHECK(chinese != 0);
    CHECK(cell(p, chinese, 1) == "88");
    CHECK(cell(p, chinese, 2) == "2");  // S003 95

    size_t english = findRow(p, "英语");
    CHECK(english != 0);
    CHECK(cell(p, english, 1) == "79");
    CHECK(cell(p, english, 2) == "3");  // S003 90、S002 81、S001 79、S004 47

    // 教师按 id 查本班学生
    auto t = call(app, tea.token, "stats.personal", {{"id", "S003"}});
    CHECK_CODE(t, sm::Code::OK);
    size_t tTotal = findRow(t, "总分");
    CHECK(tTotal != 0);
    CHECK(cell(t, tTotal, 1) == "283");
    CHECK(cell(t, tTotal, 2) == "1");

    // 未录科目的学生：绩点/总分/平均为 "-"（新建学生无成绩）
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);
    CHECK_CODE(call(app, adm.token, "admin.createUsers",
                    {{"count", "1"},
                     {"r0.id", "S101"},
                     {"r0.name", "无成绩"},
                     {"r0.gender", "女"},
                     {"r0.phone", "13800000101"},
                     {"r0.grade", "2023"},
                     {"r0.class", "1"}}),
               sm::Code::OK);
    auto n = call(app, adm.token, "stats.personal", {{"id", "S101"}});
    CHECK_CODE(n, sm::Code::OK);
    size_t nGpa = findRow(n, "绩点");
    CHECK(cell(n, nGpa, 1) == "-");
    // 班级人数随新同学变为 5
    CHECK(cell(n, nGpa, 3) == "5");
}

void caseDistribution() {
    sm::App app;
    CHECK(app.loadAll());
    auto stu = app.login("S001", "123456");
    auto tea = app.login("T001", "123456");
    CHECK(stu.ok && tea.ok);

    auto d = call(app, tea.token, "stats.distribution",
                  {{"grade", "2023"}, {"class", "1"}});
    CHECK_CODE(d, sm::Code::OK);
    CHECK(d.data.size() == 6);
    // 2023-1 共 12 人次：<60=2, 60-69=2, 70-79=2, 80-89=2, 90-100=4
    CHECK(cell(d, findRow(d, "<60"), 0) == "<60");
    CHECK(cell(d, findRow(d, "<60"), 1) == "2");
    CHECK(cell(d, findRow(d, "60-69"), 1) == "2");
    CHECK(cell(d, findRow(d, "70-79"), 1) == "2");
    CHECK(cell(d, findRow(d, "80-89"), 1) == "2");
    CHECK(cell(d, findRow(d, "90-100"), 1) == "4");

    // 学生无权限看班级分布（classAccess 拒绝学生）
    CHECK_CODE(call(app, stu.token, "stats.distribution",
                    {{"grade", "2023"}, {"class", "1"}}),
               sm::Code::Denied);
    // 教师看非本班 → 拒绝
    CHECK_CODE(call(app, tea.token, "stats.distribution",
                    {{"grade", "2023"}, {"class", "2"}}),
               sm::Code::Denied);
    // 管理员任意班级
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);
    CHECK_CODE(call(app, adm.token, "stats.distribution",
                    {{"grade", "2023"}, {"class", "2"}}),
               sm::Code::OK);
    // 缺参数
    CHECK_CODE(call(app, tea.token, "stats.distribution", {{"class", "1"}}),
               sm::Code::Invalid);
}

// ============================ 教师 ============================

void caseTeacherStudents() {
    sm::App app;
    CHECK(app.loadAll());
    auto tea = app.login("T001", "123456");
    CHECK(tea.ok);

    auto all = call(app, tea.token, "teacher.students", {{"grade", "2023"}, {"class", "1"}});
    CHECK_CODE(all, sm::Code::OK);
    CHECK(all.data.size() == 5);  // 表头 + S001..S004（S900 在 3 班）
    CHECK(cell(all, 0, 0) == "id");

    auto byId = call(app, tea.token, "teacher.students",
                     {{"grade", "2023"}, {"class", "1"}, {"keyword", "s00"}});
    CHECK_CODE(byId, sm::Code::OK);
    CHECK(byId.data.size() == 5);  // 大小写不敏感，4 个学生

    auto byName = call(app, tea.token, "teacher.students",
                       {{"grade", "2023"}, {"class", "1"}, {"keyword", "王"}});
    CHECK_CODE(byName, sm::Code::OK);
    CHECK(byName.data.size() == 2);  // 王五
    if (byName.data.size() == 2) CHECK(cell(byName, 1, 0) == "S003");

    // 学生关键字大小写不敏感
    auto upper = call(app, tea.token, "teacher.students",
                      {{"grade", "2023"}, {"class", "1"}, {"keyword", "S002"}});
    CHECK_CODE(upper, sm::Code::OK);
    CHECK(upper.data.size() == 2);
    if (upper.data.size() == 2) CHECK(cell(upper, 1, 1) == "李四");

    auto none = call(app, tea.token, "teacher.students",
                     {{"grade", "2023"}, {"class", "1"}, {"keyword", "不存在"}});
    CHECK_CODE(none, sm::Code::OK);
    CHECK(none.data.size() == 1);  // 只有表头

    // 非本班
    CHECK_CODE(call(app, tea.token, "teacher.students", {{"grade", "2023"}, {"class", "2"}}),
               sm::Code::Denied);
}

void caseTeacherEditStudent() {
    sm::App app;
    CHECK(app.loadAll());
    auto tea = app.login("T001", "123456");
    CHECK(tea.ok);

    // 部分更新：只改 phone
    auto part = call(app, tea.token, "teacher.editStudent",
                     {{"id", "S001"}, {"phone", "13911112222"}});
    CHECK_CODE(part, sm::Code::OK);
    CHECK(part.data.size() == 2);
    CHECK(cell(part, 1, 0) == "S001");
    CHECK(cell(part, 1, 1) == "张三");        // name 未动
    CHECK(cell(part, 1, 3) == "13911112222");

    auto check = call(app, tea.token, "person.info", {{"id", "S001"}});
    CHECK_CODE(check, sm::Code::OK);
    CHECK(cell(check, findRow(check, "phone"), 1) == "13911112222");

    // phone 显式传空 → 必填校验失败
    auto emptyPhone = call(app, tea.token, "teacher.editStudent",
                           {{"id", "S001"}, {"phone", ""}});
    CHECK_CODE(emptyPhone, sm::Code::Invalid);
    auto badPhone = call(app, tea.token, "teacher.editStudent",
                         {{"id", "S001"}, {"phone", "123"}});
    CHECK_CODE(badPhone, sm::Code::Invalid);
    // phone 不传也可以（部分更新）
    auto rename = call(app, tea.token, "teacher.editStudent", {{"id", "S001"}, {"name", "张三丰"}});
    CHECK_CODE(rename, sm::Code::OK);
    CHECK(cell(rename, 1, 1) == "张三丰");
    auto info = call(app, tea.token, "person.info", {{"id", "S001"}});
    CHECK_CODE(info, sm::Code::OK);
    CHECK(cell(info, findRow(info, "name"), 1) == "张三丰");

    // 性别非法
    CHECK_CODE(call(app, tea.token, "teacher.editStudent", {{"id", "S001"}, {"gender", "X"}}),
               sm::Code::Invalid);
    // 姓名超长
    CHECK_CODE(call(app, tea.token, "teacher.editStudent",
                    {{"id", "S001"}, {"name", std::string(25, 'a')}}),
               sm::Code::Invalid);
    // 非本班
    CHECK_CODE(call(app, tea.token, "teacher.editStudent", {{"id", "S005"}, {"name", "x"}}),
               sm::Code::Denied);
    // 缺 id
    CHECK_CODE(call(app, tea.token, "teacher.editStudent", {{"name", "x"}}),
               sm::Code::Invalid);
    // id 不可改：studentAccess 用的是 S001，目标就是 S001，改不了 id
    auto noIdChange = call(app, tea.token, "teacher.editStudent",
                           {{"id", "S001"}, {"name", "张三丰"}});
    CHECK_CODE(noIdChange, sm::Code::OK);
    CHECK(cell(noIdChange, 1, 0) == "S001");
}

void caseTeacherSetScore() {
    sm::App app;
    CHECK(app.loadAll());
    auto tea = app.login("T001", "123456");
    CHECK(tea.ok);
    const std::string token = tea.token;

    // 正常录入：返回整份成绩表
    auto ok = call(app, token, "teacher.setScore",
                   {{"id", "S001"}, {"subject", "语文"}, {"value", "90"}});
    CHECK_CODE(ok, sm::Code::OK);
    CHECK(cell(ok, findRow(ok, "语文"), 1) == "90");
    CHECK(cell(ok, findRow(ok, "总分"), 1) == "261");

    // 区间校验：< min / > max / 边界
    CHECK_CODE(call(app, token, "teacher.setScore",
                    {{"id", "S001"}, {"subject", "语文"}, {"value", "-1"}}),
               sm::Code::Invalid);
    CHECK_CODE(call(app, token, "teacher.setScore",
                    {{"id", "S001"}, {"subject", "语文"}, {"value", "100.5"}}),
               sm::Code::Invalid);
    CHECK_CODE(call(app, token, "teacher.setScore",
                    {{"id", "S001"}, {"subject", "语文"}, {"value", "0"}}),
               sm::Code::OK);
    CHECK_CODE(call(app, token, "teacher.setScore",
                    {{"id", "S001"}, {"subject", "语文"}, {"value", "100"}}),
               sm::Code::OK);
    // 非数字
    CHECK_CODE(call(app, token, "teacher.setScore",
                    {{"id", "S001"}, {"subject", "语文"}, {"value", "abc"}}),
               sm::Code::Invalid);
    // 无此科目
    CHECK_CODE(call(app, token, "teacher.setScore",
                    {{"id", "S001"}, {"subject", "物理"}, {"value", "80"}}),
               sm::Code::Invalid);
    // 非本班
    CHECK_CODE(call(app, token, "teacher.setScore",
                    {{"id", "S005"}, {"subject", "语文"}, {"value", "80"}}),
               sm::Code::Denied);

    // 新科目也能录（Settings 动态）：加一科后录入
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);
    CHECK_CODE(call(app, adm.token, "admin.subject.add",
                    {{"name", "物理"}, {"min", "0"}, {"max", "150"}, {"credit", "2"}}),
               sm::Code::OK);
    CHECK_CODE(call(app, token, "teacher.setScore",
                    {{"id", "S001"}, {"subject", "物理"}, {"value", "120"}}),
               sm::Code::OK);
    CHECK_CODE(call(app, token, "teacher.setScore",
                    {{"id", "S001"}, {"subject", "物理"}, {"value", "151"}}),
               sm::Code::Invalid);
}

void caseTeacherDelScore() {
    sm::App app;
    CHECK(app.loadAll());
    auto tea = app.login("T001", "123456");
    CHECK(tea.ok);

    // 删除存在科目
    auto del = call(app, tea.token, "teacher.delScore", {{"id", "S001"}, {"subject", "英语"}});
    CHECK_CODE(del, sm::Code::OK);
    CHECK(cell(del, findRow(del, "英语"), 1) == "-");
    CHECK(cell(del, findRow(del, "总分"), 1) == "180");

    // 已删再删 → NOT_FOUND
    CHECK_CODE(call(app, tea.token, "teacher.delScore", {{"id", "S001"}, {"subject", "英语"}}),
               sm::Code::NotFound);
    // 无此科目
    CHECK_CODE(call(app, tea.token, "teacher.delScore", {{"id", "S001"}, {"subject", "物理"}}),
               sm::Code::Invalid);
    // 非本班
    CHECK_CODE(call(app, tea.token, "teacher.delScore", {{"id", "S005"}, {"subject", "语文"}}),
               sm::Code::Denied);
    // 缺参数
    CHECK_CODE(call(app, tea.token, "teacher.delScore", {{"id", "S001"}}), sm::Code::Invalid);
}

void caseTeacherRanking() {
    sm::App app;
    CHECK(app.loadAll());
    auto tea = app.login("T001", "123456");
    CHECK(tea.ok);

    // 总分降序（默认 desc）：S001 259、S002 218、S003 283、S004 166
    auto desc = call(app, tea.token, "teacher.ranking", {{"grade", "2023"}, {"class", "1"}});
    CHECK_CODE(desc, sm::Code::OK);
    CHECK(desc.data.size() == 5);
    CHECK(cell(desc, 1, 0) == "1");
    CHECK(cell(desc, 1, 1) == "S003");
    CHECK(cell(desc, 2, 0) == "2");
    CHECK(cell(desc, 2, 1) == "S001");
    CHECK(cell(desc, 3, 0) == "3");
    CHECK(cell(desc, 3, 1) == "S002");
    CHECK(cell(desc, 4, 0) == "4");
    CHECK(cell(desc, 4, 1) == "S004");

    // 升序
    auto asc = call(app, tea.token, "teacher.ranking",
                    {{"grade", "2023"}, {"class", "1"}, {"order", "asc"}});
    CHECK_CODE(asc, sm::Code::OK);
    CHECK(cell(asc, 1, 1) == "S004");
    CHECK(cell(asc, 4, 1) == "S003");

    // 单科排名（语文）：S003 95, S001 88, S002 72, S004 58
    auto subj = call(app, tea.token, "teacher.ranking",
                     {{"grade", "2023"}, {"class", "1"}, {"subject", "语文"}});
    CHECK_CODE(subj, sm::Code::OK);
    CHECK(cell(subj, 1, 1) == "S003");
    CHECK(cell(subj, 1, 0) == "1");
    CHECK(cell(subj, 4, 1) == "S004");
    CHECK(cell(subj, 4, 0) == "4");

    // 缺录不参与排名：S002 的英语删掉后单科英语排名少一行
    CHECK_CODE(call(app, tea.token, "teacher.delScore", {{"id", "S002"}, {"subject", "英语"}}),
               sm::Code::OK);
    auto eng = call(app, tea.token, "teacher.ranking",
                    {{"grade", "2023"}, {"class", "1"}, {"subject", "英语"}});
    CHECK_CODE(eng, sm::Code::OK);
    CHECK(eng.data.size() == 4);  // 表头 + 3 人
    // 无名次的排最后且 rank = "-"
    bool sawDash = false;
    for (size_t i = 1; i < eng.data.size(); ++i)
        if (cell(eng, i, 0) == "-") sawDash = true;
    CHECK(sawDash);

    // 无此科目
    CHECK_CODE(call(app, tea.token, "teacher.ranking",
                    {{"grade", "2023"}, {"class", "1"}, {"subject", "物理"}}),
               sm::Code::Invalid);
    // 非本班
    CHECK_CODE(call(app, tea.token, "teacher.ranking", {{"grade", "2023"}, {"class", "2"}}),
               sm::Code::Denied);
}

void caseRankingTies() {
    sm::App app;
    CHECK(app.loadAll());
    auto tea = app.login("T001", "123456");
    CHECK(tea.ok);

    // 让 S001/S002 语文都 90：竞争排名 1,1,3,4
    CHECK_CODE(call(app, tea.token, "teacher.setScore",
                    {{"id", "S002"}, {"subject", "语文"}, {"value", "90"}}),
               sm::Code::OK);
    CHECK_CODE(call(app, tea.token, "teacher.setScore",
                    {{"id", "S001"}, {"subject", "语文"}, {"value", "90"}}),
               sm::Code::OK);
    auto r = call(app, tea.token, "teacher.ranking",
                  {{"grade", "2023"}, {"class", "1"}, {"subject", "语文"}});
    CHECK_CODE(r, sm::Code::OK);
    // 语文：S003 95 → 1；S001/S002 90 → 2,2；S004 58 → 4
    CHECK(cell(r, 1, 1) == "S003");
    CHECK(cell(r, 1, 0) == "1");
    CHECK(cell(r, 2, 0) == "2");
    CHECK(cell(r, 3, 0) == "2");
    CHECK(cell(r, 4, 0) == "4");
    // 同分按 id 稳定：S001 在 S002 前
    CHECK(cell(r, 2, 1) == "S001");
    CHECK(cell(r, 3, 1) == "S002");
}

void caseTeacherStats() {
    sm::App app;
    CHECK(app.loadAll());
    auto tea = app.login("T001", "123456");
    CHECK(tea.ok);

    auto st = call(app, tea.token, "teacher.stats", {{"grade", "2023"}, {"class", "1"}});
    CHECK_CODE(st, sm::Code::OK);
    CHECK(st.data.size() == 4);  // 表头 + 3 科
    CHECK(cell(st, 0, 0) == "科目");

    size_t chinese = findRow(st, "语文");
    CHECK(chinese != 0);
    CHECK(cell(st, chinese, 1) == "78.25");  // (88+72+95+58)/4
    CHECK(cell(st, chinese, 2) == "95");
    CHECK(cell(st, chinese, 3) == "58");
    CHECK(cell(st, chinese, 4) == "3");      // 及格人数
    CHECK(cell(st, chinese, 5) == "1");
    CHECK(cell(st, chinese, 6) == "75.00%");
    CHECK(cell(st, chinese, 7) == "4");

    // 非本班
    CHECK_CODE(call(app, tea.token, "teacher.stats", {{"grade", "2023"}, {"class", "2"}}),
               sm::Code::Denied);
}

void caseTeacherExport() {
    sm::App app;
    CHECK(app.loadAll());
    auto tea = app.login("T001", "123456");
    CHECK(tea.ok);

    for (const char* kind : {"info", "scores", "ranking", "stats"}) {
        auto ex = call(app, tea.token, "teacher.export",
                       {{"grade", "2023"}, {"class", "1"}, {"kind", kind}});
        CHECK_CODE(ex, sm::Code::OK);
        CHECK(ex.data.size() == 2);
        const std::string path = cell(ex, 1, 0);
        CHECK(!path.empty());
        CHECK(fileExists(path));
        CHECK(path.find("exports/teacher/") == 0);
    }
    // 未知 kind
    CHECK_CODE(call(app, tea.token, "teacher.export",
                    {{"grade", "2023"}, {"class", "1"}, {"kind", "bogus"}}),
               sm::Code::Invalid);
    // 非本班
    CHECK_CODE(call(app, tea.token, "teacher.export",
                    {{"grade", "2023"}, {"class", "2"}, {"kind", "info"}}),
               sm::Code::Denied);
}

void caseTeacherImportLoop() {
    sm::App app;
    CHECK(app.loadAll());
    auto tea = app.login("T001", "123456");
    CHECK(tea.ok);

    // 先 export scores，再原样 import 回闭环
    auto ex = call(app, tea.token, "teacher.export",
                   {{"grade", "2023"}, {"class", "1"}, {"kind", "scores"}});
    CHECK_CODE(ex, sm::Code::OK);
    const std::string path = cell(ex, 1, 0);
    CHECK(fileExists(path));

    // 先改一个分数，再导入应恢复原值
    CHECK_CODE(call(app, tea.token, "teacher.setScore",
                    {{"id", "S001"}, {"subject", "语文"}, {"value", "11"}}),
               sm::Code::OK);
    auto imp = call(app, tea.token, "teacher.import",
                    {{"grade", "2023"}, {"class", "1"}, {"file", path}});
    CHECK_CODE(imp, sm::Code::OK);
    CHECK(imp.data.size() == 5);  // 表头 + 4 行
    auto view = call(app, tea.token, "score.view", {{"id", "S001"}});
    CHECK_CODE(view, sm::Code::OK);
    CHECK(cell(view, findRow(view, "语文"), 1) == "88");

    // 不存在的文件
    CHECK_CODE(call(app, tea.token, "teacher.import",
                    {{"grade", "2023"}, {"class", "1"}, {"file", "exports/nope.txt"}}),
               sm::Code::Invalid);
    // 非本班
    CHECK_CODE(call(app, tea.token, "teacher.import",
                    {{"grade", "2023"}, {"class", "2"}, {"file", path}}),
               sm::Code::Denied);
}

// ==APPEND==
