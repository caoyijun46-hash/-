// parse.hpp — 解析层：行 <-> 模型。只做转换，不做交叉校验。
#pragma once

#include <string>
#include <vector>

#include "../model/model.hpp"
#include "../util/util.hpp"

namespace sm::parse {

using util::split;
using util::trim;

// ---------- User ----------
inline bool parseUser(const std::string& line, User& u) {
    auto f = split(line, '|');
    if (f.size() < 4) return false;
    u.id = trim(f[0]);
    if (u.id.empty()) return false;
    u.password = f[1];
    int lv = 0;
    if (!util::parseInt(trim(f[2]), lv)) return false;
    u.level = levelFromInt(lv);
    u.enabled = (trim(f[3]) != "0");
    return true;
}

inline std::string formatUser(const User& u) {
    return u.id + "|" + u.password + "|" + std::to_string(static_cast<int>(u.level)) + "|" +
           (u.enabled ? "1" : "0");
}

// ---------- Student ----------
inline bool parseStudent(const std::string& line, Student& s) {
    auto f = split(line, '|');
    if (f.size() < 6) return false;
    s.id = trim(f[0]);
    if (s.id.empty()) return false;
    s.name = trim(f[1]);
    s.gender = trim(f[2]);
    s.phone = trim(f[3]);
    if (!util::parseInt(trim(f[4]), s.classInfo.grade)) return false;
    s.classInfo.className = trim(f[5]);
    return true;
}

inline std::string formatStudent(const Student& s) {
    return s.id + "|" + s.name + "|" + s.gender + "|" + s.phone + "|" +
           std::to_string(s.classInfo.grade) + "|" + s.classInfo.className;
}

// ---------- Teacher ----------
inline bool parseTeacher(const std::string& line, Teacher& t) {
    auto f = split(line, '|');
    if (f.size() < 5) return false;
    t.id = trim(f[0]);
    if (t.id.empty()) return false;
    t.name = trim(f[1]);
    t.gender = trim(f[2]);
    t.phone = trim(f[3]);
    t.classes.clear();
    std::string cls = trim(f[4]);
    if (!cls.empty()) {
        for (const auto& piece : split(cls, ';', false)) {
            auto gp = split(piece, ':', false);
            if (gp.size() != 2) return false;
            Class c;
            if (!util::parseInt(trim(gp[0]), c.grade)) return false;
            c.className = trim(gp[1]);
            if (c.className.empty()) return false;
            t.classes.push_back(c);
        }
    }
    return true;
}

inline std::string formatTeacher(const Teacher& t) {
    std::vector<std::string> cs;
    for (const auto& c : t.classes) cs.push_back(std::to_string(c.grade) + ":" + c.className);
    return t.id + "|" + t.name + "|" + t.gender + "|" + t.phone + "|" + util::join(cs, ";");
}

// ---------- Score ----------
inline bool parseScore(const std::string& line, Score& sc) {
    auto f = split(line, '|');
    if (f.size() < 1) return false;
    sc.id = trim(f[0]);
    if (sc.id.empty()) return false;
    sc.items.clear();
    if (f.size() >= 2) {
        std::string body = trim(f[1]);
        if (!body.empty()) {
            for (const auto& piece : split(body, ',', false)) {
                auto kv = split(piece, ':', false);
                if (kv.size() != 2) return false;
                ScoreItem it;
                it.subject = trim(kv[0]);
                if (it.subject.empty()) return false;
                if (!util::parseDouble(trim(kv[1]), it.value)) return false;
                sc.items.push_back(it);
            }
        }
    }
    return true;
}

inline std::string formatScore(const Score& sc) {
    std::vector<std::string> parts;
    for (const auto& it : sc.items) parts.push_back(it.subject + ":" + util::formatNumber(it.value, 2));
    return sc.id + "|" + util::join(parts, ",");
}

// ---------- Settings / config ----------
// 一行科目 name|min|max|credit，或 key=... / ttl=...
inline bool parseConfigLine(const std::string& line, Settings& st) {
    std::string l = trim(line);
    if (l.empty() || l[0] == '#') return true;  // 空行/注释
    if (util::startsWith(l, "key=")) {
        st.key = l.substr(4);
        return true;
    }
    if (util::startsWith(l, "ttl=")) {
        long long ttl = 0;
        if (!util::parseLL(l.substr(4), ttl) || ttl <= 0) return false;
        st.ttl = ttl;
        return true;
    }
    auto f = split(l, '|');
    if (f.size() < 4) return false;
    Subject s;
    s.name = trim(f[0]);
    if (s.name.empty()) return false;
    if (!util::parseDouble(trim(f[1]), s.min)) return false;
    if (!util::parseDouble(trim(f[2]), s.max)) return false;
    if (!util::parseDouble(trim(f[3]), s.credit)) return false;
    st.subjects.push_back(s);
    return true;
}

inline std::string formatSubject(const Subject& s) {
    return s.name + "|" + util::formatNumber(s.min, 2) + "|" + util::formatNumber(s.max, 2) + "|" +
           util::formatNumber(s.credit, 2);
}

// ---------- Log ----------
inline bool parseLog(const std::string& line, LogEntry& e) {
    auto f = util::splitLimit(line, '|', 6);
    if (f.size() < 6) return false;
    e.time = f[0];
    e.actorId = f[1];
    int lv = 0;
    util::parseInt(f[2], lv);
    e.level = levelFromInt(lv);
    e.funcName = f[3];
    e.ok = (f[4] == "OK");
    e.detail = f[5];
    return true;
}

inline std::string formatLog(const LogEntry& e) {
    // detail 内禁 '|'，保险起见替换
    std::string d = e.detail;
    for (char& c : d)
        if (c == '|') c = '/';
    return e.time + "|" + e.actorId + "|" + std::to_string(static_cast<int>(e.level)) + "|" +
           e.funcName + "|" + (e.ok ? "OK" : "FAIL") + "|" + d;
}

}  // namespace sm::parse
