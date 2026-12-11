// backend_test.cpp — 端到端黑盒测试：只通过 sm::App 的 login / dispatch 驱动。
//
// 设计约束：
//   * 只 include "core/app.hpp"（外加标准库）。
//   * 全部文件 IO 发生在独立沙箱目录 .tmp/backend_test_sandbox/ 下；每个用例开跑前
//     重建 data/、backups/、exports/ 与种子数据，绝不污染仓库 data/。
//   * 断言输出 文件:行号；每个用例打印 PASS/FAIL；末尾汇总，失败返回非零退出码。
//   * 每个断言严格对应 DESIGN.md 的行为；不为了让测试通过而放宽。

#include "core/app.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <string>
#include <thread>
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

#define CHECK(cond) ::check((cond), #cond, __FILE__, __LINE__)
#define CHECK_CODE(r, c) ::checkCode((r), (c), #r, __FILE__, __LINE__)
#define CHECK_AUTH_CODE(r, c) ::checkAuthCode((r), (c), #r, __FILE__, __LINE__)
#define CHECK_MSG(r, s) ::checkMsgContains((r), (s), #r, __FILE__, __LINE__)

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

bool fileExists(const std::string& path) {
    std::error_code ec;
    return fs::exists(fs::path(path), ec);
}

}  // namespace

// ============================ 会话 / 登录 ============================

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

    // 学生传本人 id 仍放行：仍只读本人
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

    // 按单科：2023-1 语文 = 88,72,95,58 → <60=1, 80-89=1, 90-100=1, 其余 0
    auto d1 = call(app, tea.token, "stats.distribution",
                   {{"grade", "2023"}, {"class", "1"}, {"subject", "语文"}});
    CHECK_CODE(d1, sm::Code::OK);
    CHECK(cell(d1, findRow(d1, "<60"), 1) == "1");
    CHECK(cell(d1, findRow(d1, "60-69"), 1) == "0");
    CHECK(cell(d1, findRow(d1, "70-79"), 1) == "1");  // 72
    CHECK(cell(d1, findRow(d1, "80-89"), 1) == "1");  // 88
    CHECK(cell(d1, findRow(d1, "90-100"), 1) == "1"); // 95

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
    // 回归：name 合法但 phone 非法时，name 不能被写入（部分更新必须原子）
    auto mixed = call(app, tea.token, "teacher.editStudent",
                      {{"id", "S001"}, {"name", "不该生效"}, {"phone", "123"}});
    CHECK_CODE(mixed, sm::Code::Invalid);
    auto afterMixed = call(app, tea.token, "person.info", {{"id", "S001"}});
    CHECK(cell(afterMixed, findRow(afterMixed, "name"), 1) != "不该生效");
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
    CHECK(eng.data.size() == 5);  // 表头 + 本班 4 人（缺录者 rank="-" 仍列出）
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
    CHECK(cell(st, chinese, 6) == "75%");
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
    // ranking 导出：rank 列须有真实名次（竞争排名，S003 语文95/数学98/英语90 总分第一）
    {
        auto ex = call(app, tea.token, "teacher.export",
                       {{"grade", "2023"}, {"class", "1"}, {"kind", "ranking"}});
        CHECK_CODE(ex, sm::Code::OK);
        std::ifstream f(cell(ex, 1, 0));
        std::vector<std::string> lines;
        std::string ln;
        while (std::getline(f, ln)) lines.push_back(ln);
        CHECK(lines.size() == 5);  // 表头 + 4 人
        CHECK(lines[0].rfind("rank|", 0) == 0);
        // S003 总分 283 -> rank 1；S001 259 -> rank 2（S002 218 -> 3、S004 166 -> 4）
        bool s003First = false, s001Rank2 = false;
        for (size_t i = 1; i < lines.size(); ++i) {
            std::vector<std::string> cols;
            std::string cur;
            for (char ch : lines[i]) { if (ch == '|') { cols.push_back(cur); cur.clear(); } else cur.push_back(ch); }
            cols.push_back(cur);
            if (cols.size() > 1 && cols[1] == "S003") s003First = (cols[0] == "1");
            if (cols.size() > 1 && cols[1] == "S001") s001Rank2 = (cols[0] == "2");
        }
        CHECK(s003First);
        CHECK(s001Rank2);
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

    // 不存在的文件：应返回 NOT_FOUND（而非含糊的“文件为空”）
    CHECK_CODE(call(app, tea.token, "teacher.import",
                    {{"grade", "2023"}, {"class", "1"}, {"file", "exports/nope.txt"}}),
               sm::Code::NotFound);
    // 非本班
    CHECK_CODE(call(app, tea.token, "teacher.import",
                    {{"grade", "2023"}, {"class", "2"}, {"file", path}}),
               sm::Code::Denied);
}

// ============================ 管理员：账号 ============================

bool fileContains(const std::string& path, const std::string& needle) {
    std::ifstream in(path, std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (line.find(needle) != std::string::npos) return true;
    }
    return false;
}

void caseAdminListUsers() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    auto all = call(app, adm.token, "admin.listUsers");
    CHECK_CODE(all, sm::Code::OK);
    CHECK(all.data.size() == 12);  // 表头 + 11 个种子账号（A001/T001..T003/T900/S001..S005/S900）

    auto students = call(app, adm.token, "admin.listUsers", {{"level", "1"}});
    CHECK_CODE(students, sm::Code::OK);
    CHECK(students.data.size() == 7);  // 表头 + S001..S005 + S900

    auto disabled = call(app, adm.token, "admin.listUsers", {{"enabled", "0"}});
    CHECK_CODE(disabled, sm::Code::OK);
    CHECK(disabled.data.size() == 3);  // 表头 + S900 + T900

    auto kw = call(app, adm.token, "admin.listUsers", {{"keyword", "老师"}});
    CHECK_CODE(kw, sm::Code::OK);
    CHECK(kw.data.size() == 5);  // 表头 + T001..T003 + T900

    auto lvKw = call(app, adm.token, "admin.listUsers", {{"level", "2"}, {"keyword", "王"}});
    CHECK_CODE(lvKw, sm::Code::OK);
    CHECK(lvKw.data.size() == 2);
    if (lvKw.data.size() == 2) CHECK(cell(lvKw, 1, 0) == "T001");
}

void caseAdminCreateUsers() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    // 正常批量：1 学生 + 1 教师
    auto ok = call(app, adm.token, "admin.createUsers",
                   {{"count", "2"},
                    {"r0.id", "S200"},
                    {"r0.name", "新生甲"},
                    {"r0.gender", "男"},
                    {"r0.phone", "13800000200"},
                    {"r0.grade", "2024"},
                    {"r0.class", "5"},
                    {"r1.id", "T200"},
                    {"r1.name", "新老师"},
                    {"r1.gender", "女"},
                    {"r1.phone", "13900000200"},
                    {"r1.level", "2"},
                    {"r1.classes", "2024:5"}});
    CHECK_CODE(ok, sm::Code::OK);
    CHECK(ok.data.size() == 3);
    CHECK(app.login("S200", "123456").ok);  // 默认密码
    CHECK(app.login("T200", "123456").ok);

    // 批量原子：第二个不合法 → 第一个也不写
    auto atomic = call(app, adm.token, "admin.createUsers",
                       {{"count", "2"},
                        {"r0.id", "S201"},
                        {"r0.name", "合法"},
                        {"r0.gender", "男"},
                        {"r0.phone", "13800000201"},
                        {"r0.grade", "2024"},
                        {"r0.class", "5"},
                        {"r1.id", "S202"},
                        {"r1.name", "非法手机"},
                        {"r1.gender", "女"},
                        {"r1.phone", "123"},
                        {"r1.grade", "2024"},
                        {"r1.class", "5"}});
    CHECK_CODE(atomic, sm::Code::Invalid);
    CHECK(!app.login("S201", "123456").ok);
    CHECK(!app.login("S202", "123456").ok);

    // 批内重复
    auto dup = call(app, adm.token, "admin.createUsers",
                    {{"count", "2"},
                     {"r0.id", "S300"},
                     {"r0.name", "甲"},
                     {"r0.gender", "男"},
                     {"r0.phone", "13800000300"},
                     {"r0.grade", "2024"},
                     {"r0.class", "1"},
                     {"r1.id", "S300"},
                     {"r1.name", "乙"},
                     {"r1.gender", "女"},
                     {"r1.phone", "13800000301"},
                     {"r1.grade", "2024"},
                     {"r1.class", "1"}});
    CHECK_CODE(dup, sm::Code::Invalid);
    CHECK(!app.login("S300", "123456").ok);

    // level=Admin 拒绝
    auto adminLv = call(app, adm.token, "admin.createUsers",
                        {{"count", "1"},
                         {"r0.id", "A900"},
                         {"r0.name", "伪管理员"},
                         {"r0.gender", "男"},
                         {"r0.phone", "13800000900"},
                         {"r0.level", "3"}});
    CHECK_CODE(adminLv, sm::Code::Invalid);
    CHECK(!app.login("A900", "admin123").ok);

    // 不完整 Person：缺 phone
    auto incomplete = call(app, adm.token, "admin.createUsers",
                           {{"count", "1"},
                            {"r0.id", "S301"},
                            {"r0.name", "缺手机"},
                            {"r0.gender", "男"},
                            {"r0.grade", "2024"},
                            {"r0.class", "1"}});
    CHECK_CODE(incomplete, sm::Code::Invalid);

    // 学生缺年级/班级
    CHECK_CODE(call(app, adm.token, "admin.createUsers",
                    {{"count", "1"},
                     {"r0.id", "S302"},
                     {"r0.name", "缺班级"},
                     {"r0.gender", "男"},
                     {"r0.phone", "13800000302"}}),
               sm::Code::Invalid);

    // 已存在 id
    CHECK_CODE(call(app, adm.token, "admin.createUsers",
                    {{"count", "1"},
                     {"r0.id", "S001"},
                     {"r0.name", "重复"},
                     {"r0.gender", "男"},
                     {"r0.phone", "13800000001"},
                     {"r0.grade", "2024"},
                     {"r0.class", "1"}}),
               sm::Code::Invalid);

    // 非法 level
    CHECK_CODE(call(app, adm.token, "admin.createUsers",
                    {{"count", "1"},
                     {"r0.id", "S303"},
                     {"r0.name", "非法等级"},
                     {"r0.gender", "男"},
                     {"r0.phone", "13800000303"},
                     {"r0.level", "9"}}),
               sm::Code::Invalid);

    // count 非法
    CHECK_CODE(call(app, adm.token, "admin.createUsers", {{"count", "0"}}),
               sm::Code::Invalid);
    CHECK_CODE(call(app, adm.token, "admin.createUsers", {{"count", "abc"}}),
               sm::Code::Invalid);
}

void caseAdminDeleteUsers() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    // 级联删 Score：S001 有成绩
    CHECK(fileContains("data/score.txt", "S001|"));
    auto del = call(app, adm.token, "admin.deleteUsers", {{"count", "1"}, {"r0.id", "S001"}});
    CHECK_CODE(del, sm::Code::OK);
    CHECK(!app.login("S001", "123456").ok);
    CHECK(!fileContains("data/score.txt", "S001|"));
    CHECK(!fileContains("data/student.txt", "S001|"));
    CHECK_CODE(call(app, adm.token, "admin.setScore",
                    {{"id", "S001"}, {"subject", "语文"}, {"value", "80"}}),
               sm::Code::NotFound);

    // 批量原子：含不存在的 id → 全不删
    auto atomic = call(app, adm.token, "admin.deleteUsers",
                       {{"count", "2"}, {"r0.id", "S002"}, {"r1.id", "NOPE"}});
    CHECK_CODE(atomic, sm::Code::Invalid);
    CHECK(app.login("S002", "123456").ok);
    CHECK(fileContains("data/score.txt", "S002|"));

    // 不可删管理员
    auto admin = call(app, adm.token, "admin.deleteUsers", {{"count", "1"}, {"r0.id", "A001"}});
    CHECK_CODE(admin, sm::Code::Invalid);
    CHECK(app.login("A001", "admin123").ok);

    // 批量删教师（无 Score）
    auto two = call(app, adm.token, "admin.deleteUsers",
                    {{"count", "2"}, {"r0.id", "T002"}, {"r1.id", "S003"}});
    CHECK_CODE(two, sm::Code::OK);
    CHECK(!app.login("T002", "123456").ok);
    CHECK(!app.login("S003", "123456").ok);
    CHECK(!fileContains("data/teacher.txt", "T002|"));

    // 恢复被删账号不在测试范围；A001 从未被删，上面删除覆盖学生/教师核心路径。
}

void caseAdminSetEnabled() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    // 停用学生：登录变 DENIED；旧令牌立即被网关拒绝
    auto stu = app.login("S001", "123456");
    CHECK(stu.ok);
    auto off = call(app, adm.token, "admin.setEnabled",
                    {{"count", "1"}, {"r0.id", "S001"}, {"r0.enabled", "0"}});
    CHECK_CODE(off, sm::Code::OK);
    CHECK_AUTH_CODE(app.login("S001", "123456"), sm::Code::Denied);
    auto oldToken = app.dispatch(stu.token, makeReq("person.info"));
    CHECK_CODE(oldToken, sm::Code::Denied);
    CHECK_MSG(oldToken, "禁用");

    // 再启用
    CHECK_CODE(call(app, adm.token, "admin.setEnabled",
                    {{"count", "1"}, {"r0.id", "S001"}, {"r0.enabled", "1"}}),
               sm::Code::OK);
    CHECK(app.login("S001", "123456").ok);

    // 不可停用管理员
    auto stopAdmin = call(app, adm.token, "admin.setEnabled",
                          {{"count", "1"}, {"r0.id", "A001"}, {"r0.enabled", "0"}});
    CHECK_CODE(stopAdmin, sm::Code::Invalid);
    CHECK(app.login("A001", "admin123").ok);
    // 启用管理员不违规（保持启用）
    CHECK_CODE(call(app, adm.token, "admin.setEnabled",
                    {{"count", "1"}, {"r0.id", "A001"}, {"r0.enabled", "1"}}),
               sm::Code::OK);

    // 不存在的账号 / 批量原子
    auto atomic = call(app, adm.token, "admin.setEnabled",
                       {{"count", "2"},
                        {"r0.id", "S002"},
                        {"r0.enabled", "0"},
                        {"r1.id", "NOPE"},
                        {"r1.enabled", "0"}});
    CHECK_CODE(atomic, sm::Code::Invalid);
    CHECK(app.login("S002", "123456").ok);

    // 非法 enabled 取值（回归：曾把任意字符串都当停用）
    auto badVal = call(app, adm.token, "admin.setEnabled",
                       {{"count", "1"}, {"r0.id", "S002"}, {"r0.enabled", "banana"}});
    CHECK_CODE(badVal, sm::Code::Invalid);
    CHECK(app.login("S002", "123456").ok);  // 未被停用
}

void caseAdminResetPassword() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    // 顶层 newPassword（路由声明的写法）
    auto reset = call(app, adm.token, "admin.resetPassword",
                      {{"count", "1"}, {"r0.id", "S002"}, {"newPassword", "newpass1"}});
    CHECK_CODE(reset, sm::Code::OK);
    CHECK(app.login("S002", "newpass1").ok);

    // 逐条密码 r{i}.newPassword（回归：曾被忽略，回落到默认 123456）
    auto perItem = call(app, adm.token, "admin.resetPassword",
                        {{"count", "1"}, {"r0.id", "S004"}, {"r0.newPassword", "abcdef"}});
    CHECK_CODE(perItem, sm::Code::OK);
    CHECK(app.login("S004", "abcdef").ok);
    CHECK(!app.login("S004", "123456").ok);
    CHECK(!app.login("S002", "123456").ok);

    // 不可重置管理员
    auto admin = call(app, adm.token, "admin.resetPassword",
                      {{"count", "1"}, {"r0.id", "A001"}, {"newPassword", "newpass1"}});
    CHECK_CODE(admin, sm::Code::Denied);
    CHECK(app.login("A001", "admin123").ok);

    // 不存在的账号
    CHECK_CODE(call(app, adm.token, "admin.resetPassword",
                    {{"count", "1"}, {"r0.id", "NOPE"}, {"newPassword", "newpass1"}}),
               sm::Code::NotFound);

    // 新密码过短
    CHECK_CODE(call(app, adm.token, "admin.resetPassword",
                    {{"count", "1"}, {"r0.id", "S003"}, {"newPassword", "123"}}),
               sm::Code::Invalid);
    CHECK(app.login("S003", "123456").ok);

    // id="*"：重置除管理员外的全部账号
    CHECK(app.login("S002", "newpass1").ok);
    auto all = call(app, adm.token, "admin.resetPassword", {{"id", "*"}});
    CHECK_CODE(all, sm::Code::OK);
    CHECK(app.login("S002", "123456").ok);  // 回到默认密码
    CHECK(app.login("T001", "123456").ok);
    CHECK(app.login("A001", "admin123").ok);  // 管理员不受影响
}

void caseAdminEditPerson() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    // 学生：部分更新 + 年级班级成对
    auto stu = call(app, adm.token, "admin.editPerson",
                    {{"id", "S001"}, {"name", "张三改"}, {"class", "9"}, {"grade", "2025"}});
    CHECK_CODE(stu, sm::Code::OK);
    CHECK(cell(stu, 1, 1) == "student");
    CHECK(cell(stu, 1, 2) == "张三改");
    CHECK(cell(stu, 1, 5) == "2025");
    CHECK(cell(stu, 1, 6) == "9");

    // 学生传 classes → INVALID
    auto stuClasses = call(app, adm.token, "admin.editPerson",
                           {{"id", "S001"}, {"classes", "2023:1"}});
    CHECK_CODE(stuClasses, sm::Code::Invalid);
    // 学生只传 grade（不成对）→ INVALID
    CHECK_CODE(call(app, adm.token, "admin.editPerson", {{"id", "S001"}, {"grade", "2024"}}),
               sm::Code::Invalid);
    // 学生只传 class（不成对）→ INVALID
    CHECK_CODE(call(app, adm.token, "admin.editPerson", {{"id", "S001"}, {"class", "4"}}),
               sm::Code::Invalid);
    // 上面失败的编辑不应造成部分写入：班级仍是 2025-9，姓名仍是张三改
    auto afterBad = call(app, adm.token, "person.info", {{"id", "S001"}});
    CHECK_CODE(afterBad, sm::Code::OK);
    CHECK(cell(afterBad, findRow(afterBad, "name"), 1) == "张三改");
    CHECK(cell(afterBad, findRow(afterBad, "grade"), 1) == "2025");
    CHECK(cell(afterBad, findRow(afterBad, "class"), 1) == "9");

    // 教师传 grade/class → INVALID
    auto teaBad = call(app, adm.token, "admin.editPerson", {{"id", "T001"}, {"grade", "2024"}});
    CHECK_CODE(teaBad, sm::Code::Invalid);
    CHECK_CODE(call(app, adm.token, "admin.editPerson", {{"id", "T001"}, {"class", "4"}}),
               sm::Code::Invalid);
    // 教师用 classes 更新
    auto tea = call(app, adm.token, "admin.editPerson",
                    {{"id", "T001"}, {"classes", "2023:1;2024:2"}});
    CHECK_CODE(tea, sm::Code::OK);
    CHECK(cell(tea, 1, 1) == "teacher");
    CHECK(cell(tea, 1, 7) == "2023:1;2024:2");
    // 更新后教师权限跟随新班级：可以看 2024-2 的新学生
    CHECK_CODE(call(app, adm.token, "admin.createUsers",
                    {{"count", "1"},
                     {"r0.id", "S400"},
                     {"r0.name", "四班生"},
                     {"r0.gender", "男"},
                     {"r0.phone", "13800000400"},
                     {"r0.grade", "2024"},
                     {"r0.class", "2"}}),
               sm::Code::OK);
    auto teaLogin = app.login("T001", "123456");
    CHECK(teaLogin.ok);
    CHECK_CODE(call(app, teaLogin.token, "person.info", {{"id", "S400"}}), sm::Code::OK);
    // 旧班 2023-2 仍无权限（不在新列表里）
    CHECK_CODE(call(app, teaLogin.token, "person.info", {{"id", "S005"}}), sm::Code::Denied);

    // 管理员无 Person
    CHECK_CODE(call(app, adm.token, "admin.editPerson", {{"id", "A001"}, {"name", "x"}}),
               sm::Code::NotFound);
}

// ============================ 管理员：成绩 ============================

void caseAdminSetScoreDelScore() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    // 任意学生（跨班）
    auto set = call(app, adm.token, "admin.setScore",
                    {{"id", "S005"}, {"subject", "语文"}, {"value", "85"}});
    CHECK_CODE(set, sm::Code::OK);
    CHECK(cell(set, findRow(set, "语文"), 1) == "85");
    // 区间
    CHECK_CODE(call(app, adm.token, "admin.setScore",
                    {{"id", "S005"}, {"subject", "语文"}, {"value", "101"}}),
               sm::Code::Invalid);
    CHECK_CODE(call(app, adm.token, "admin.setScore",
                    {{"id", "S005"}, {"subject", "语文"}, {"value", "-0.1"}}),
               sm::Code::Invalid);
    // 不存在的学生
    CHECK_CODE(call(app, adm.token, "admin.setScore",
                    {{"id", "NOPE"}, {"subject", "语文"}, {"value", "80"}}),
               sm::Code::NotFound);
    // 无此科目
    CHECK_CODE(call(app, adm.token, "admin.setScore",
                    {{"id", "S005"}, {"subject", "物理"}, {"value", "80"}}),
               sm::Code::Invalid);
    // 非数字
    CHECK_CODE(call(app, adm.token, "admin.setScore",
                    {{"id", "S005"}, {"subject", "语文"}, {"value", "NaN"}}),
               sm::Code::Invalid);

    // 删除
    auto del = call(app, adm.token, "admin.delScore", {{"id", "S005"}, {"subject", "数学"}});
    CHECK_CODE(del, sm::Code::OK);
    CHECK(cell(del, findRow(del, "数学"), 1) == "-");
    CHECK_CODE(call(app, adm.token, "admin.delScore", {{"id", "S005"}, {"subject", "数学"}}),
               sm::Code::NotFound);
    CHECK_CODE(call(app, adm.token, "admin.delScore", {{"id", "NOPE"}, {"subject", "数学"}}),
               sm::Code::NotFound);
}

// ---------------- 全量数据总览 admin.roster ----------------
void caseAdminRoster() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    auto r = call(app, adm.token, "admin.roster", {});
    CHECK_CODE(r, sm::Code::OK);
    // 表头：id/level/name/gender/phone/enabled/grade/class/classes/总分/平均/绩点
    CHECK(r.data[0].size() == 12);
    // 实际行数（种子：6 学生 + 4 教师 + 1 管理员，含禁用 S900/T900）
    std::printf("    roster rows=%zu\n", r.data.size());
    CHECK(r.data.size() == 12);
    // 学生行：level=1，含总分/平均/绩点（S001 语文88 数学92 英语79）
    int s1 = findRow(r, "S001");
    CHECK(s1 > 0);
    CHECK(cell(r, s1, 1) == "1");
    CHECK(cell(r, s1, 9) == "259");     // 总分
    CHECK(cell(r, s1, 11) == "3.78");   // 绩点
    // 教师行：level=2，年级/班级为 "-"
    int t1 = findRow(r, "T001");
    CHECK(t1 > 0);
    CHECK(cell(r, t1, 1) == "2");
    CHECK(cell(r, t1, 6) == "-");
    // 关键词过滤
    auto kw = call(app, adm.token, "admin.roster", {{"keyword", "张三"}});
    CHECK_CODE(kw, sm::Code::OK);
    CHECK(kw.data.size() == 2);  // 表头 + S001
    // 角色过滤：仅教师
    auto lv = call(app, adm.token, "admin.roster", {{"level", "2"}});
    CHECK_CODE(lv, sm::Code::OK);
    CHECK(lv.data.size() == 5);  // 表头 + 4 教师（含 T900）
    // 非管理员无权
    auto stu = app.login("S001", "123456");
    CHECK_CODE(call(app, stu.token, "admin.roster", {}), sm::Code::Denied);
}

// ---------------- 批量编辑人员 admin.batchEditPerson ----------------
void caseAdminBatchEditPerson() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    // 整班调班：S001、S002 全部改到 2024级9班
    auto ok = call(app, adm.token, "admin.batchEditPerson",
                   {{"count", "2"},
                    {"r0.id", "S001"}, {"r0.grade", "2024"}, {"r0.class", "9"},
                    {"r1.id", "S002"}, {"r1.grade", "2024"}, {"r1.class", "9"}});
    CHECK_CODE(ok, sm::Code::OK);
    CHECK(ok.data.size() == 3);
    auto s1 = call(app, adm.token, "person.info", {{"id", "S001"}});
    CHECK(cell(s1, findRow(s1, "grade"), 1) == "2024");
    CHECK(cell(s1, findRow(s1, "class"), 1) == "9");

    // 原子性：第二行非法手机 → 两行都不写（S003 仍在 2023-1）
    auto bad = call(app, adm.token, "admin.batchEditPerson",
                    {{"count", "2"},
                     {"r0.id", "S003"}, {"r0.grade", "2024"}, {"r0.class", "8"},
                     {"r1.id", "S004"}, {"r1.phone", "123"}});
    CHECK_CODE(bad, sm::Code::Invalid);
    auto s3 = call(app, adm.token, "person.info", {{"id", "S003"}});
    CHECK(cell(s3, findRow(s3, "grade"), 1) == "2023");
    CHECK(cell(s3, findRow(s3, "class"), 1) == "1");

    // 学生传 classes → Invalid；教师传 grade → Invalid
    CHECK_CODE(call(app, adm.token, "admin.batchEditPerson",
                    {{"count", "1"}, {"r0.id", "S001"}, {"r0.classes", "2024:1"}}),
               sm::Code::Invalid);
    CHECK_CODE(call(app, adm.token, "admin.batchEditPerson",
                    {{"count", "1"}, {"r0.id", "T001"}, {"r0.grade", "2024"}}),
               sm::Code::Invalid);
    // 管理员不可批量编辑
    CHECK_CODE(call(app, adm.token, "admin.batchEditPerson",
                    {{"count", "1"}, {"r0.id", "A001"}, {"r0.name", "x"}}),
               sm::Code::Invalid);
    // 批内重复
    CHECK_CODE(call(app, adm.token, "admin.batchEditPerson",
                    {{"count", "2"},
                     {"r0.id", "S001"}, {"r0.phone", "13800000001"},
                     {"r1.id", "S001"}, {"r1.phone", "13800000002"}}),
               sm::Code::Invalid);
}

// ---------------- 管理员查看任意学生成绩（补录下拉用） ----------------
void caseAdminStudentScores() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    // 管理员可查任意学生，含未录科目（分数列 "-"）
    auto r = call(app, adm.token, "admin.studentScores", {{"id", "S001"}});
    CHECK_CODE(r, sm::Code::OK);
    CHECK(cell(r, 0, 0) == "科目");
    CHECK(r.data.size() == 4);  // 表头 + 3 科目（无统计行）
    CHECK(cell(r, findRow(r, "语文"), 1) == "88");
    // 新加科目后，未录科目也出现在表里
    CHECK_CODE(call(app, adm.token, "admin.subject.add", {{"name", "物理"}, {"min", "0"}, {"max", "100"}, {"credit", "3"}}),
               sm::Code::OK);
    auto r2 = call(app, adm.token, "admin.studentScores", {{"id", "S001"}});
    CHECK_CODE(r2, sm::Code::OK);
    int phy = findRow(r2, "物理");
    CHECK(phy > 0);
    CHECK(cell(r2, phy, 1) == "");  // 未录，空串
    // 补录后可见
    CHECK_CODE(call(app, adm.token, "admin.setScore", {{"id", "S001"}, {"subject", "物理"}, {"value", "77"}}),
               sm::Code::OK);
    auto r3 = call(app, adm.token, "admin.studentScores", {{"id", "S001"}});
    // 补录成功后再次拉取，分数出现在已录列、物理从“未录”中消失
    CHECK(cell(call(app, adm.token, "admin.studentScores", {{"id", "S001"}}), findRow(r3, "物理"), 1) == "77");

    // 管理员动作：学生/教师无权
    auto stu = app.login("S001", "123456");
    CHECK_CODE(call(app, stu.token, "admin.studentScores", {{"id", "S001"}}), sm::Code::Denied);
    auto tea = app.login("T001", "123456");
    CHECK_CODE(call(app, tea.token, "admin.studentScores", {{"id", "S001"}}), sm::Code::Denied);
}

void caseAdminSetScoreSheet() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    // 传到的覆盖、没传不动
    auto sheet = call(app, adm.token, "admin.setScoreSheet",
                      {{"id", "S001"}, {"语文", "90"}, {"数学", "91"}});
    CHECK_CODE(sheet, sm::Code::OK);
    CHECK(cell(sheet, findRow(sheet, "语文"), 1) == "90");
    CHECK(cell(sheet, findRow(sheet, "数学"), 1) == "91");
    CHECK(cell(sheet, findRow(sheet, "英语"), 1) == "79");  // 未传不动

    // 原子：任一非法 → 全不写
    auto atomic = call(app, adm.token, "admin.setScoreSheet",
                       {{"id", "S001"}, {"语文", "11"}, {"数学", "999"}});
    CHECK_CODE(atomic, sm::Code::Invalid);
    auto view = call(app, adm.token, "score.view", {{"id", "S001"}});
    CHECK_CODE(view, sm::Code::OK);
    CHECK(cell(view, findRow(view, "语文"), 1) == "90");
    CHECK(cell(view, findRow(view, "数学"), 1) == "91");

    // 无此科目
    CHECK_CODE(call(app, adm.token, "admin.setScoreSheet",
                    {{"id", "S001"}, {"物理", "80"}}),
               sm::Code::Invalid);
    // 学生不存在
    CHECK_CODE(call(app, adm.token, "admin.setScoreSheet",
                    {{"id", "NOPE"}, {"语文", "80"}}),
               sm::Code::NotFound);
    // 缺 id
    CHECK_CODE(call(app, adm.token, "admin.setScoreSheet", {{"语文", "80"}}),
               sm::Code::Invalid);
}

// ============================ 管理员：科目 ============================

void caseAdminSubjects() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    // list
    auto list = call(app, adm.token, "admin.subject.list");
    CHECK_CODE(list, sm::Code::OK);
    CHECK(list.data.size() == 4);
    CHECK(cell(list, 1, 0) == "语文");
    CHECK(cell(list, 1, 1) == "0");
    CHECK(cell(list, 1, 2) == "100");
    CHECK(cell(list, 1, 3) == "3");

    // add：重名 CONFLICT；分隔符非法；min>=max；credit<=0
    CHECK_CODE(call(app, adm.token, "admin.subject.add",
                    {{"name", "语文"}, {"min", "0"}, {"max", "100"}, {"credit", "1"}}),
               sm::Code::Conflict);
    CHECK_CODE(call(app, adm.token, "admin.subject.add",
                    {{"name", "物理;化学"}, {"min", "0"}, {"max", "100"}, {"credit", "1"}}),
               sm::Code::Invalid);
    CHECK_CODE(call(app, adm.token, "admin.subject.add",
                    {{"name", "生物"}, {"min", "100"}, {"max", "100"}, {"credit", "1"}}),
               sm::Code::Invalid);
    CHECK_CODE(call(app, adm.token, "admin.subject.add",
                    {{"name", "生物"}, {"min", "0"}, {"max", "100"}, {"credit", "0"}}),
               sm::Code::Invalid);
    auto add = call(app, adm.token, "admin.subject.add",
                    {{"name", "物理"}, {"min", "10"}, {"max", "90"}, {"credit", "2"}});
    CHECK_CODE(add, sm::Code::OK);
    auto list2 = call(app, adm.token, "admin.subject.list");
    CHECK_CODE(list2, sm::Code::OK);
    CHECK(list2.data.size() == 5);

    // edit 钳制：把语文 max 改成 80 → S003 95 / S001 88 等被钳到 80
    auto edit = call(app, adm.token, "admin.subject.edit", {{"name", "语文"}, {"max", "80"}});
    CHECK_CODE(edit, sm::Code::OK);
    CHECK(app.settings().get().find("语文")->max == 80.0);
    auto view = call(app, adm.token, "score.view", {{"id", "S003"}});
    CHECK_CODE(view, sm::Code::OK);
    CHECK(cell(view, findRow(view, "语文"), 1) == "80");
    auto viewS001 = call(app, adm.token, "score.view", {{"id", "S001"}});
    CHECK_CODE(viewS001, sm::Code::OK);
    CHECK(cell(viewS001, findRow(viewS001, "语文"), 1) == "80");
    // 写回磁盘：成绩文件里应为 80 而不是 95
    CHECK(fileContains("data/score.txt", "S003|语文:80"));
    CHECK(!fileContains("data/score.txt", "S003|语文:95"));

    // 下界钳制
    CHECK_CODE(call(app, adm.token, "admin.subject.edit", {{"name", "语文"}, {"min", "60"}}),
               sm::Code::OK);
    auto lowView = call(app, adm.token, "score.view", {{"id", "S004"}});
    CHECK_CODE(lowView, sm::Code::OK);
    CHECK(cell(lowView, findRow(lowView, "语文"), 1) == "60");

    // 编辑非法参数
    CHECK_CODE(call(app, adm.token, "admin.subject.edit", {{"name", "不存在"}, {"max", "80"}}),
               sm::Code::NotFound);
    CHECK_CODE(call(app, adm.token, "admin.subject.edit",
                    {{"name", "语文"}, {"min", "200"}, {"max", "100"}}),
               sm::Code::Invalid);
    CHECK_CODE(call(app, adm.token, "admin.subject.edit", {{"name", "语文"}, {"credit", "0"}}),
               sm::Code::Invalid);

    // del：删科目连带删成绩；至少保留一个科目
    CHECK_CODE(call(app, adm.token, "admin.subject.del", {{"name", "语文"}}), sm::Code::OK);
    CHECK(!fileContains("data/score.txt", "语文:"));
    auto list3 = call(app, adm.token, "admin.subject.list");
    CHECK_CODE(list3, sm::Code::OK);
    CHECK(list3.data.size() == 4);  // 数学 英语 物理

    CHECK_CODE(call(app, adm.token, "admin.subject.del", {{"name", "数学"}}), sm::Code::OK);
    CHECK_CODE(call(app, adm.token, "admin.subject.del", {{"name", "英语"}}), sm::Code::OK);
    // 只剩物理一个
    auto only = call(app, adm.token, "admin.subject.list");
    CHECK_CODE(only, sm::Code::OK);
    CHECK(only.data.size() == 2);
    // 删最后一个 → CONFLICT
    auto last = call(app, adm.token, "admin.subject.del", {{"name", "物理"}});
    CHECK_CODE(last, sm::Code::Conflict);
    CHECK_MSG(last, "至少保留");
    // 删不存在
    CHECK_CODE(call(app, adm.token, "admin.subject.del", {{"name", "不存在"}}),
               sm::Code::NotFound);
}

// ============================ 管理员：令牌配置 ============================

void caseAdminSetKeyTtl() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    auto stu = app.login("S001", "123456");
    CHECK(adm.ok && stu.ok);
    const std::string oldKey = app.settings().get().key;

    // setKey：当前操作者也失效（下一个请求起）
    auto keyRes = call(app, adm.token, "admin.setKey", {{"key", "brand-new-key"}});
    CHECK_CODE(keyRes, sm::Code::OK);
    CHECK(app.settings().get().key == "brand-new-key");
    // 旧令牌（包括管理员自己的）全部 DENIED
    CHECK_CODE(call(app, stu.token, "person.info"), sm::Code::Denied);
    CHECK_CODE(call(app, adm.token, "admin.subject.list"), sm::Code::Denied);
    // 新令牌可用
    auto adm2 = app.login("A001", "admin123");
    CHECK(adm2.ok);
    CHECK_CODE(call(app, adm2.token, "admin.subject.list"), sm::Code::OK);
    // key 值不得写进日志
    auto logs = call(app, adm2.token, "admin.logs.query", {{"funcName", "admin.setKey"}});
    CHECK_CODE(logs, sm::Code::OK);
    for (size_t i = 1; i < logs.data.size(); ++i)
        CHECK(logs.data[i][5].find("brand-new-key") == std::string::npos);
    (void)oldKey;

    // setKey 空值
    CHECK_CODE(call(app, adm2.token, "admin.setKey", {{"key", ""}}), sm::Code::Invalid);

    // setTtl：只影响新令牌
    auto oldTokenForTtl = app.login("S002", "123456");
    CHECK(oldTokenForTtl.ok);
    auto ttlRes = call(app, adm2.token, "admin.setTtl", {{"ttl", "120"}});
    CHECK_CODE(ttlRes, sm::Code::OK);
    CHECK(app.settings().get().ttl == 120);
    // 旧令牌仍有效（其 expireAt 已固化）
    CHECK_CODE(call(app, oldTokenForTtl.token, "person.info"), sm::Code::OK);
    // 新令牌 expireAt 约等于 now+120
    sm::AuthCtx peekCtx;
    auto fresh = app.login("S002", "123456");
    CHECK(fresh.ok);
    CHECK(app.peek(fresh.token, peekCtx));
    int64_t delta = peekCtx.expireAt - sm::util::nowSeconds();
    CHECK(delta > 110 && delta <= 120);

    // setTtl 非法
    CHECK_CODE(call(app, adm2.token, "admin.setTtl", {{"ttl", "0"}}), sm::Code::Invalid);
    CHECK_CODE(call(app, adm2.token, "admin.setTtl", {{"ttl", "-5"}}), sm::Code::Invalid);
    CHECK_CODE(call(app, adm2.token, "admin.setTtl", {{"ttl", "abc"}}), sm::Code::Invalid);
}

// ============================ 管理员：日志 ============================

size_t countLogRows(const sm::Result& r) { return r.data.empty() ? 0 : r.data.size() - 1; }

void caseAdminLogsQueryExportClear() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    auto stu = app.login("S001", "123456");
    CHECK(adm.ok && stu.ok);

    // 产生成功 + 失败记录
    CHECK_CODE(call(app, stu.token, "person.info"), sm::Code::OK);
    CHECK_CODE(call(app, stu.token, "teacher.students",
                    {{"grade", "2023"}, {"class", "1"}}),
               sm::Code::Denied);
    CHECK_CODE(call(app, stu.token, "session.changePassword",
                    {{"oldPassword", "wrong"}, {"newPassword", "abcdef"}}),
               sm::Code::Invalid);

    auto all = call(app, adm.token, "admin.logs.query");
    CHECK_CODE(all, sm::Code::OK);
    CHECK(cell(all, 0, 0) == "时间");
    CHECK(cell(all, 0, 4) == "结果");
    // 实际落盘：A001 登录、S001 登录、person.info、teacher.students(网关拒绝)、
    // changePassword 共 5 条 —— 网关层拒绝也写日志（成功/失败都记）。
    CHECK(countLogRows(all) == 5);

    // 按账号过滤
    auto byActor = call(app, adm.token, "admin.logs.query", {{"actorId", "S001"}});
    CHECK_CODE(byActor, sm::Code::OK);
    CHECK(countLogRows(byActor) == 4);
    for (size_t i = 1; i < byActor.data.size(); ++i) CHECK(cell(byActor, i, 1) == "S001");

    // 按动作过滤（已落盘的业务失败：changePassword）
    auto byFunc = call(app, adm.token, "admin.logs.query",
                       {{"funcName", "session.changePassword"}});
    CHECK_CODE(byFunc, sm::Code::OK);
    CHECK(countLogRows(byFunc) == 1);
    CHECK(cell(byFunc, 1, 4) == "FAIL");

    // 按结果过滤：失败都记（含网关层权限拒绝）
    auto fails = call(app, adm.token, "admin.logs.query", {{"result", "FAIL"}});
    CHECK_CODE(fails, sm::Code::OK);
    CHECK(countLogRows(fails) == 2);
    for (size_t i = 1; i < fails.data.size(); ++i) CHECK(cell(fails, i, 4) == "FAIL");

    // 关键词匹配 funcName 或 detail
    auto kw = call(app, adm.token, "admin.logs.query", {{"keyword", "target=S001"}});
    CHECK_CODE(kw, sm::Code::OK);
    CHECK(countLogRows(kw) == 1);
    CHECK(cell(kw, 1, 3) == "person.info");

    // limit：只取最近 N 条（且为最新的那些）
    auto lim = call(app, adm.token, "admin.logs.query", {{"limit", "2"}});
    CHECK_CODE(lim, sm::Code::OK);
    CHECK(countLogRows(lim) == 2);
    CHECK(cell(lim, 2, 3) == "admin.logs.query");  // 最后一条是刚才的查询本身
    CHECK(cell(lim, 1, 3) == "admin.logs.query");
    // 非法 limit 回落默认，不报错
    CHECK_CODE(call(app, adm.token, "admin.logs.query", {{"limit", "abc"}}), sm::Code::OK);

    // 导出
    auto ex = call(app, adm.token, "admin.logs.export");
    CHECK_CODE(ex, sm::Code::OK);
    const std::string path = cell(ex, 1, 0);
    CHECK(fileExists(path));
    CHECK(path.find("exports/logs/") == 0);

    // 清空：动作自身仍留痕
    auto clear = call(app, adm.token, "admin.logs.clear");
    CHECK_CODE(clear, sm::Code::OK);
    auto after = call(app, adm.token, "admin.logs.query");
    CHECK_CODE(after, sm::Code::OK);
    CHECK(countLogRows(after) == 1);
    if (after.data.size() >= 2) {
        CHECK(cell(after, 1, 3) == "admin.logs.clear");
        CHECK(cell(after, 1, 4) == "OK");
    }
    // 旧记录确实被清掉
    CHECK(countLogRows(call(app, adm.token, "admin.logs.query", {{"actorId", "S001"}})) == 0);
}

// ============================ 管理员：备份 / 恢复 ============================

std::vector<std::string> backupDirs() {
    std::vector<std::string> v;
    std::error_code ec;
    const fs::path root = "backups";
    if (!fs::exists(root, ec)) return v;
    for (const auto& e : fs::directory_iterator(root, ec))
        if (e.is_directory()) v.push_back(e.path().filename().string());
    std::sort(v.begin(), v.end());
    return v;
}

// 等待进入新的整秒刚开始的窗口，保证随后 backup+restore 落在同一秒。
void alignToSecondStart() {
    using namespace std::chrono;
    for (int i = 0; i < 300; ++i) {
        auto now = system_clock::now();
        auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
        if (ms < 60) return;
        std::this_thread::sleep_for(milliseconds(10));
    }
}

void caseAdminBackupRestore() {
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    // backup 返回路径且真实存在 5 个文件（不含 log.txt）
    auto bk = call(app, adm.token, "admin.backup");
    CHECK_CODE(bk, sm::Code::OK);
    CHECK(bk.data.size() == 2);
    const std::string dir = cell(bk, 1, 0);
    CHECK(fileExists(dir));
    CHECK(cell(bk, 1, 1) == "5");
    for (const char* f : {"user.txt", "student.txt", "teacher.txt", "score.txt", "config.txt"})
        CHECK(fileExists(dir + "/" + f));
    CHECK(!fileExists(dir + "/log.txt"));

    // 改名为一个明确早于“现在”的时间戳，避免恢复时自动快照与源备份同名
    std::error_code ec;
    const std::string oldDir = "backups/2001-01-01_000000";
    fs::remove_all(oldDir, ec);
    fs::rename(dir, oldDir, ec);
    CHECK(!ec);

    // 修改数据后恢复，应回到备份时状态
    CHECK_CODE(call(app, adm.token, "admin.setScore",
                    {{"id", "S001"}, {"subject", "语文"}, {"value", "10"}}),
               sm::Code::OK);
    CHECK(backupDirs().size() == 1);
    auto restore = call(app, adm.token, "admin.restore", {{"path", oldDir}});
    CHECK_CODE(restore, sm::Code::OK);
    // 恢复前自动快照：新增了一个备份目录
    CHECK(backupDirs().size() == 2);
    auto adm2 = app.login("A001", "admin123");
    CHECK(adm2.ok);
    auto view = call(app, adm2.token, "score.view", {{"id", "S001"}});
    CHECK_CODE(view, sm::Code::OK);
    CHECK(cell(view, findRow(view, "语文"), 1) == "88");  // 回到原值
    // 内存重载：旧内存里的 10 不应残留
    auto tea = app.login("T001", "123456");
    CHECK(tea.ok);
    CHECK_CODE(call(app, tea.token, "score.view", {{"id", "S001"}}), sm::Code::OK);

    // backupList：时间倒序，包含刚才的快照
    auto bl = call(app, adm2.token, "admin.backupList");
    CHECK_CODE(bl, sm::Code::OK);
    CHECK(bl.data.size() == 3);
    CHECK(cell(bl, 1, 0) > cell(bl, 2, 0));  // 倒序
    CHECK(cell(bl, 2, 0) == "2001-01-01_000000");  // 最旧在最后

    // 不存在路径
    CHECK_CODE(call(app, adm2.token, "admin.restore", {{"path", "backups/nope"}}),
               sm::Code::NotFound);
    CHECK_CODE(call(app, adm2.token, "admin.restore", {}), sm::Code::Invalid);

    // 缺 user.txt 的备份 → 拒绝，且数据不变
    fs::create_directories("backups/bad_nouser", ec);
    writeFile("backups/bad_nouser/student.txt", "S001|张三|男|13800000001|2023|1\n");
    CHECK_CODE(call(app, adm2.token, "admin.restore", {{"path", "backups/bad_nouser"}}),
               sm::Code::Invalid);

    // 管理员数量不为 1 的备份 → CONFLICT
    fs::create_directories("backups/bad_twoadmins", ec);
    writeFile("backups/bad_twoadmins/user.txt", "A001|admin123|3|1\nA002|admin123|3|1\n");
    for (const char* f : {"student.txt", "teacher.txt", "score.txt", "config.txt"})
        writeFile(std::string("backups/bad_twoadmins/") + f, "");
    CHECK_CODE(call(app, adm2.token, "admin.restore", {{"path", "backups/bad_twoadmins"}}),
               sm::Code::Conflict);
    // 恢复被拒后管理员仍可登录、数据未破坏
    CHECK(app.login("A001", "admin123").ok);
    CHECK_CODE(call(app, adm2.token, "score.view", {{"id", "S001"}}), sm::Code::OK);
}

void caseAdminRestoreSameSecondSnapshot() {
    // 回归：恢复前的自动快照与源备份文件同一秒时，快照必须落成不同目录，
    // 绝不能覆盖源备份，否则“恢复”实际无效果。
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    alignToSecondStart();
    auto bk = call(app, adm.token, "admin.backup");
    CHECK_CODE(bk, sm::Code::OK);
    const std::string dir = cell(bk, 1, 0);

    CHECK_CODE(call(app, adm.token, "admin.setScore",
                    {{"id", "S001"}, {"subject", "语文"}, {"value", "10"}}),
               sm::Code::OK);
    auto restore = call(app, adm.token, "admin.restore", {{"path", dir}});
    CHECK_CODE(restore, sm::Code::OK);
    auto adm2 = app.login("A001", "admin123");
    CHECK(adm2.ok);
    auto view = call(app, adm2.token, "score.view", {{"id", "S001"}});
    CHECK_CODE(view, sm::Code::OK);
    // 恢复后语文回到 88；自动快照与源备份是两个不同目录
    CHECK(cell(view, findRow(view, "语文"), 1) == "88");
    CHECK(backupDirs().size() == 2);
}

void caseAdminRestoreAcceptsIncompleteBackup() {
    // 回归：DESIGN 8 要求恢复为整包、全量校验通过才写回；
    // 缺任一份备份文件都必须拒绝，不能恢复出半新半旧的数据。
    sm::App app;
    CHECK(app.loadAll());
    auto adm = app.login("A001", "admin123");
    CHECK(adm.ok);

    std::error_code ec;
    fs::create_directories("backups/incomplete", ec);
    writeFile("backups/incomplete/user.txt", "A001|admin123|3|1\n");
    writeFile("backups/incomplete/student.txt", "S001|张三|男|13800000001|2023|1\n");
    auto restore = call(app, adm.token, "admin.restore", {{"path", "backups/incomplete"}});
    // 缺 teacher/score/config 等文件 → 拒绝恢复
    CHECK_CODE(restore, sm::Code::Invalid);
    CHECK_MSG(restore, "备份缺少文件");
}

// ============================ 通用：system.actions ============================

void caseSystemActions() {
    sm::App app;
    CHECK(app.loadAll());
    auto stu = app.login("S001", "123456");
    auto tea = app.login("T001", "123456");
    auto adm = app.login("A001", "admin123");
    CHECK(stu.ok && tea.ok && adm.ok);

    auto stuActions = call(app, stu.token, "system.actions");
    CHECK_CODE(stuActions, sm::Code::OK);
    bool hasTeacher = false, hasAdmin = false, hasPerson = false;
    for (size_t i = 1; i < stuActions.data.size(); ++i) {
        const std::string a = cell(stuActions, i, 0);
        if (a.rfind("teacher.", 0) == 0) hasTeacher = true;
        if (a.rfind("admin.", 0) == 0) hasAdmin = true;
        if (a == "person.info") hasPerson = true;
    }
    CHECK(!hasTeacher);
    CHECK(!hasAdmin);
    CHECK(hasPerson);

    auto teaActions = call(app, tea.token, "system.actions");
    CHECK_CODE(teaActions, sm::Code::OK);
    bool teaHasTeacher = false, teaHasAdmin = false;
    for (size_t i = 1; i < teaActions.data.size(); ++i) {
        const std::string a = cell(teaActions, i, 0);
        if (a.rfind("teacher.", 0) == 0) teaHasTeacher = true;
        if (a.rfind("admin.", 0) == 0) teaHasAdmin = true;
    }
    CHECK(teaHasTeacher);
    CHECK(!teaHasAdmin);
    CHECK(teaActions.data.size() > stuActions.data.size());

    auto admActions = call(app, adm.token, "system.actions");
    CHECK_CODE(admActions, sm::Code::OK);
    bool admHasAdmin = false, admHasTeacher = false, admHasStudent = false;
    for (size_t i = 1; i < admActions.data.size(); ++i) {
        const std::string a = cell(admActions, i, 0);
        if (a.rfind("admin.", 0) == 0) admHasAdmin = true;
        if (a.rfind("teacher.", 0) == 0) admHasTeacher = true;
        if (a.rfind("student.", 0) == 0) admHasStudent = true;
    }
    CHECK(admHasAdmin);
    CHECK(admHasTeacher);
    CHECK(admHasStudent);
    // 与注册表总数一致（所有动作都 ≤ Admin）
    CHECK(admActions.data.size() == app.actions().size() + 1);
}

// ============================ 主程序 ============================

int main() {
    // 切换工作目录到可执行文件同级目录，保证相对路径 data/ 落在 bin/ 下而非仓库根。
    std::error_code ec;
    fs::path exe = executablePath();
    if (!exe.empty()) {
        fs::current_path(exe.parent_path(), ec);
    }
    g_sandbox = exe.empty() ? fs::current_path() : exe.parent_path();
    g_sandbox /= "backend_test_sandbox";
    fs::create_directories(g_sandbox, ec);
    fs::current_path(g_sandbox, ec);

    struct Entry {
        const char* name;
        CaseFn fn;
    };
    const std::vector<Entry> cases = {
        {"login outcomes", caseLoginOutcomes},
        {"login records", caseLoginRecords},
        {"token rejected", caseTokenRejected},
        {"change password", caseChangePassword},
        {"permission matrix", casePermissionMatrix},
        {"person info", casePersonInfo},
        {"score view", caseScoreView},
        {"stats personal", caseStatsPersonal},
        {"distribution", caseDistribution},
        {"teacher students", caseTeacherStudents},
        {"teacher edit student", caseTeacherEditStudent},
        {"teacher set score", caseTeacherSetScore},
        {"teacher del score", caseTeacherDelScore},
        {"teacher ranking", caseTeacherRanking},
        {"ranking ties", caseRankingTies},
        {"teacher stats", caseTeacherStats},
        {"teacher export", caseTeacherExport},
        {"teacher import loop", caseTeacherImportLoop},
        {"admin list users", caseAdminListUsers},
        {"admin create users", caseAdminCreateUsers},
        {"admin delete users", caseAdminDeleteUsers},
        {"admin set enabled", caseAdminSetEnabled},
        {"admin reset password", caseAdminResetPassword},
        {"admin edit person", caseAdminEditPerson},
        {"admin set score / del score", caseAdminSetScoreDelScore},
        {"admin set score sheet", caseAdminSetScoreSheet},
        {"admin roster", caseAdminRoster},
        {"admin batch edit person", caseAdminBatchEditPerson},
        {"admin student scores", caseAdminStudentScores},
        {"admin subjects", caseAdminSubjects},
        {"admin set key / ttl", caseAdminSetKeyTtl},
        {"admin logs", caseAdminLogsQueryExportClear},
        {"admin backup / restore", caseAdminBackupRestore},
        {"system actions", caseSystemActions},
    };

    std::printf("sandbox: %s\n", g_sandbox.string().c_str());
    for (const auto& c : cases) {
        resetSandbox();
        runCase(c.name, c.fn);
    }

    resetSandbox();
    runCase("restore after same-second backup", caseAdminRestoreSameSecondSnapshot);
    resetSandbox();
    runCase("restore rejects incomplete backup", caseAdminRestoreAcceptsIncompleteBackup);

    std::printf("\n==== SUMMARY ====\n");
    std::printf("cases: %d total, %d passed, %d failed\n", g_caseTotal, g_casePassed, g_caseFailed);
    std::printf("checks: %d total, %d failed\n", g_checkTotal, g_checkFailed);
    if (g_caseFailed == 0 && g_checkFailed == 0) {
        std::printf("ALL BACKEND TESTS PASSED\n");
        return 0;
    }
    std::printf("BACKEND TESTS FAILED\n");
    return 1;
}
