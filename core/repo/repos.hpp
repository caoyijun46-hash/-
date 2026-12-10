// repos.hpp — 仓储层：内存表 + 落盘。Repo 只做存储，不做授权与跨实体编排。
#pragma once

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "../model/model.hpp"
#include "../parse/parse.hpp"
#include "../paths.hpp"
#include "../file/file_layer.hpp"
#include "../util/util.hpp"

namespace sm {

class UserRepo {
public:
    void load(const std::string& path) {
        users_.clear();
        for (const auto& line : file::readLines(path)) {
            User u;
            if (parse::parseUser(line, u)) users_[u.id] = u;
        }
    }
    bool save(const std::string& path) const {
        std::vector<std::string> lines;
        for (const auto& kv : users_) lines.push_back(parse::formatUser(kv.second));
        return file::writeLines(path, lines);
    }
    User* get(const std::string& id) {
        auto it = users_.find(id);
        return it == users_.end() ? nullptr : &it->second;
    }
    const User* get(const std::string& id) const {
        auto it = users_.find(id);
        return it == users_.end() ? nullptr : &it->second;
    }
    bool exists(const std::string& id) const { return users_.count(id) > 0; }
    void put(const User& u) { users_[u.id] = u; }
    bool erase(const std::string& id) { return users_.erase(id) > 0; }
    std::vector<User> all() const {
        std::vector<User> v;
        for (const auto& kv : users_) v.push_back(kv.second);
        return v;
    }
    size_t size() const { return users_.size(); }

private:
    std::map<std::string, User> users_;  // 有序，输出稳定
};

class StudentRepo {
public:
    void load(const std::string& path) {
        students_.clear();
        for (const auto& line : file::readLines(path)) {
            Student s;
            if (parse::parseStudent(line, s)) students_[s.id] = s;
        }
    }
    bool save(const std::string& path) const {
        std::vector<std::string> lines;
        for (const auto& kv : students_) lines.push_back(parse::formatStudent(kv.second));
        return file::writeLines(path, lines);
    }
    Student* get(const std::string& id) {
        auto it = students_.find(id);
        return it == students_.end() ? nullptr : &it->second;
    }
    const Student* get(const std::string& id) const {
        auto it = students_.find(id);
        return it == students_.end() ? nullptr : &it->second;
    }
    bool exists(const std::string& id) const { return students_.count(id) > 0; }
    void put(const Student& s) { students_[s.id] = s; }
    bool erase(const std::string& id) { return students_.erase(id) > 0; }
    std::vector<Student> ofClass(int grade, const std::string& className) const {
        std::vector<Student> v;
        for (const auto& kv : students_)
            if (kv.second.classInfo.grade == grade && kv.second.classInfo.className == className)
                v.push_back(kv.second);
        return v;
    }
    std::vector<const Student*> ofClassPtr(int grade, const std::string& className) const {
        std::vector<const Student*> v;
        for (const auto& kv : students_)
            if (kv.second.classInfo.grade == grade && kv.second.classInfo.className == className)
                v.push_back(&kv.second);
        return v;
    }
    std::vector<Student> all() const {
        std::vector<Student> v;
        for (const auto& kv : students_) v.push_back(kv.second);
        return v;
    }
    size_t size() const { return students_.size(); }

private:
    std::map<std::string, Student> students_;
};

class TeacherRepo {
public:
    void load(const std::string& path) {
        teachers_.clear();
        for (const auto& line : file::readLines(path)) {
            Teacher t;
            if (parse::parseTeacher(line, t)) teachers_[t.id] = t;
        }
    }
    bool save(const std::string& path) const {
        std::vector<std::string> lines;
        for (const auto& kv : teachers_) lines.push_back(parse::formatTeacher(kv.second));
        return file::writeLines(path, lines);
    }
    Teacher* get(const std::string& id) {
        auto it = teachers_.find(id);
        return it == teachers_.end() ? nullptr : &it->second;
    }
    const Teacher* get(const std::string& id) const {
        auto it = teachers_.find(id);
        return it == teachers_.end() ? nullptr : &it->second;
    }
    bool exists(const std::string& id) const { return teachers_.count(id) > 0; }
    void put(const Teacher& t) { teachers_[t.id] = t; }
    bool erase(const std::string& id) { return teachers_.erase(id) > 0; }
    std::vector<Teacher> all() const {
        std::vector<Teacher> v;
        for (const auto& kv : teachers_) v.push_back(kv.second);
        return v;
    }
    size_t size() const { return teachers_.size(); }

private:
    std::map<std::string, Teacher> teachers_;
};

class ScoreRepo {
public:
    void load(const std::string& path) {
        scores_.clear();
        for (const auto& line : file::readLines(path)) {
            Score s;
            if (parse::parseScore(line, s)) scores_[s.id] = s;
        }
    }
    bool save(const std::string& path) const {
        std::vector<std::string> lines;
        for (const auto& kv : scores_) lines.push_back(parse::formatScore(kv.second));
        return file::writeLines(path, lines);
    }
    // 不存在的学生成绩会创建空记录
    Score& ensure(const std::string& studentId) {
        auto it = scores_.find(studentId);
        if (it == scores_.end()) {
            Score s;
            s.id = studentId;
            it = scores_.emplace(studentId, s).first;
        }
        return it->second;
    }
    Score* get(const std::string& id) {
        auto it = scores_.find(id);
        return it == scores_.end() ? nullptr : &it->second;
    }
    const Score* get(const std::string& id) const {
        auto it = scores_.find(id);
        return it == scores_.end() ? nullptr : &it->second;
    }
    bool erase(const std::string& id) { return scores_.erase(id) > 0; }
    const std::map<std::string, Score>& allMap() const { return scores_; }
    size_t size() const { return scores_.size(); }

private:
    std::map<std::string, Score> scores_;
};

class SettingsRepo {
public:
    void load(const std::string& path) {
        settings_ = Settings{};
        for (const auto& line : file::readLines(path)) parse::parseConfigLine(line, settings_);
    }
    bool save(const std::string& path) const {
        std::vector<std::string> lines;
        for (const auto& s : settings_.subjects) lines.push_back(parse::formatSubject(s));
        lines.push_back("key=" + settings_.key);
        lines.push_back("ttl=" + std::to_string(settings_.ttl));
        return file::writeLines(path, lines);
    }
    Settings& get() { return settings_; }
    const Settings& get() const { return settings_; }

private:
    Settings settings_;
};

}  // namespace sm
