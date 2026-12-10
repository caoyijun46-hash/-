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
              "S900|孙八|男|13800000006|2023|1\n");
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

// ==APPEND==
