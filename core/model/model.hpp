// model.hpp — 数据模型。只依赖标准库与契约层的 Level。
#pragma once

#include <string>
#include <vector>

#include "../contract.hpp"

namespace sm {

struct User {
    std::string id;
    std::string password;
    Level level = Level::Student;
    bool enabled = true;
};

struct Person {
    std::string id;
    std::string name;
    std::string gender;
    std::string phone;
};

struct Class {
    int grade = 0;
    std::string className;

    bool operator==(const Class& o) const {
        return grade == o.grade && className == o.className;
    }
};

struct Student : Person {
    Class classInfo;
};

struct Teacher : Person {
    std::vector<Class> classes;
};

struct ScoreItem {
    std::string subject;
    double value = 0.0;
};

struct Score {
    std::string id;  // studentId
    std::vector<ScoreItem> items;

    const ScoreItem* find(const std::string& subject) const {
        for (const auto& it : items)
            if (it.subject == subject) return &it;
        return nullptr;
    }
    ScoreItem* find(const std::string& subject) {
        for (auto& it : items)
            if (it.subject == subject) return &it;
        return nullptr;
    }
};

struct Subject {
    std::string name;
    double min = 0.0;
    double max = 100.0;
    double credit = 1.0;
};

struct Settings {
    std::vector<Subject> subjects;
    std::string key;
    long long ttl = 1800;

    const Subject* find(const std::string& name) const {
        for (const auto& s : subjects)
            if (s.name == name) return &s;
        return nullptr;
    }
};

struct AuthCtx {
    std::string id;
    Level level = Level::Student;
    long long expireAt = 0;
};

struct LogEntry {
    std::string time;
    std::string actorId;
    Level level = Level::Student;
    std::string funcName;
    bool ok = false;
    std::string detail;
};

}  // namespace sm
