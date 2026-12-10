// contract.hpp — 前后端契约。只依赖标准库。
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

namespace sm {

using Row   = std::vector<std::string>;
using Table = std::vector<Row>;   // 第 0 行是表头

enum class Level : int { Student = 1, Teacher = 2, Admin = 3 };

enum class Code { OK, Denied, NotFound, Invalid, Conflict, IO, Err };

inline const char* codeName(Code c) {
    switch (c) {
        case Code::OK:        return "OK";
        case Code::Denied:    return "DENIED";
        case Code::NotFound:  return "NOT_FOUND";
        case Code::Invalid:   return "INVALID";
        case Code::Conflict:  return "CONFLICT";
        case Code::IO:        return "IO";
        case Code::Err:       return "ERR";
    }
    return "ERR";
}

inline const char* levelName(Level l) {
    switch (l) {
        case Level::Student: return "学生";
        case Level::Teacher: return "教师";
        case Level::Admin:   return "管理员";
    }
    return "?";
}

inline Level levelFromInt(int v) {
    if (v >= 3) return Level::Admin;
    if (v == 2) return Level::Teacher;
    return Level::Student;
}

struct Request {
    std::string action;
    std::unordered_map<std::string, std::string> params;

    bool has(const std::string& k) const { return params.find(k) != params.end(); }
    std::string get(const std::string& k, const std::string& dflt = "") const {
        auto it = params.find(k);
        return it == params.end() ? dflt : it->second;
    }
};

struct Result {
    bool  ok = false;
    Code  code = Code::Err;
    std::string msg;
    Table data;

    static Result makeOk(std::string m = "", Table t = {}) {
        Result r; r.ok = true; r.code = Code::OK; r.msg = std::move(m); r.data = std::move(t); return r;
    }
    static Result make(Code c, std::string m, Table t = {}) {
        Result r; r.ok = (c == Code::OK); r.code = c; r.msg = std::move(m); r.data = std::move(t); return r;
    }
    static Result deny(std::string m = "无权执行该操作") { return make(Code::Denied, std::move(m)); }
    static Result notFound(std::string m = "未找到") { return make(Code::NotFound, std::move(m)); }
    static Result invalid(std::string m = "参数不合法") { return make(Code::Invalid, std::move(m)); }
    static Result conflict(std::string m = "数据冲突") { return make(Code::Conflict, std::move(m)); }
    static Result io(std::string m = "文件读写失败") { return make(Code::IO, std::move(m)); }
};

struct AuthResult {
    bool  ok = false;
    Code  code = Code::Err;
    std::string msg;
    std::string token;
};

struct ActionSpec {
    std::string action;
    Level level = Level::Student;
    std::string desc;
    std::vector<std::string> params;
};

// ---- Table helpers ----

inline Table makeTable(std::vector<std::string> header) {
    Table t;
    t.push_back(std::move(header));
    return t;
}

inline void addRow(Table& t, std::vector<std::string> row) {
    t.push_back(std::move(row));
}

}  // namespace sm
