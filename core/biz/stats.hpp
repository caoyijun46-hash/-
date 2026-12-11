// stats.hpp — 统计与排名。业务真相只在这里实现一次。
#pragma once

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "../contract.hpp"
#include "../model/model.hpp"
#include "common.hpp"

namespace sm::biz {

// 单科绩点：60 分以下 0，60→1.0，100→5.0
inline double subjectPoint(double score) {
    if (score < 60.0) return 0.0;
    double p = score / 10.0 - 5.0;
    if (p > 5.0) p = 5.0;
    return p;
}

struct StudentAgg {
    std::string id;
    std::string name;
    std::map<std::string, double> subject;  // 已录科目
    double total = 0.0;
    int    recorded = 0;
    double average = 0.0;
    double gpa = 0.0;  // 学分加权绩点
};

// 聚合某班全部学生。
inline std::vector<StudentAgg> aggregateClass(const ServiceContext& c, int grade,
                                              const std::string& cls) {
    std::vector<StudentAgg> out;
    const Settings& st = c.settings.get();
    for (const Student& s : c.students.ofClass(grade, cls)) {
        StudentAgg a;
        a.id = s.id;
        a.name = s.name;
        const Score* sc = c.scores.get(s.id);
        double creditSum = 0.0, weighted = 0.0;
        for (const auto& subj : st.subjects) {
            const ScoreItem* it = sc ? sc->find(subj.name) : nullptr;
            if (!it) continue;
            a.subject[subj.name] = it->value;
            a.total += it->value;
            ++a.recorded;
            weighted += subjectPoint(it->value) * subj.credit;
            creditSum += subj.credit;
        }
        a.average = a.recorded ? a.total / a.recorded : 0.0;
        a.gpa = creditSum > 0.0 && a.recorded ? weighted / creditSum : 0.0;
        out.push_back(std::move(a));
    }
    return out;
}

// 竞争排名（1,2,2,4）。key 取值越小名次越前。equal 为并列判定。
// participants: 参与排名的 key（有序）。返回 id->rank。
inline std::map<std::string, int> competitiveRanks(
    const std::vector<std::pair<std::string, double>>& keyed, bool ascending) {
    std::vector<std::pair<std::string, double>> v = keyed;
    std::sort(v.begin(), v.end(), [&](const auto& a, const auto& b) {
        if (std::fabs(a.second - b.second) > 1e-9)
            return ascending ? a.second < b.second : a.second > b.second;
        return a.first < b.first;  // 同分按 id 稳定
    });
    std::map<std::string, int> rank;
    int lastRank = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        bool tie = i > 0 && std::fabs(v[i].second - v[i - 1].second) < 1e-9;
        int r = tie ? lastRank : static_cast<int>(i) + 1;
        rank[v[i].first] = r;
        lastRank = r;
    }
    return rank;
}

// 分数段统计：<60,60-69,70-79,80-89,90-100（全科合计人次）
// 班级分数段分布。subject 为空=所有科目合计（人次）；指定科目=仅该科（人数），更可读。
inline Table distributionTable(const ServiceContext& c, int grade, const std::string& cls,
                               const std::string& subject = "") {
    static const char* names[] = {"<60", "60-69", "70-79", "80-89", "90-100"};
    long counts[5] = {0, 0, 0, 0, 0};
    const Settings& st = c.settings.get();
    const bool oneSubject = !subject.empty() && st.find(subject) != nullptr;
    for (const Student& s : c.students.ofClass(grade, cls)) {
        const Score* sc = c.scores.get(s.id);
        if (!sc) continue;
        if (oneSubject) {
            const ScoreItem* it = sc->find(subject);
            if (!it) continue;
            double v = it->value;
            if (v < 60) counts[0]++;
            else if (v < 70) counts[1]++;
            else if (v < 80) counts[2]++;
            else if (v < 90) counts[3]++;
            else counts[4]++;
            continue;
        }
        for (const auto& subj : st.subjects) {
            const ScoreItem* it = sc->find(subj.name);
            if (!it) continue;
            double v = it->value;
            if (v < 60) counts[0]++;
            else if (v < 70) counts[1]++;
            else if (v < 80) counts[2]++;
            else if (v < 90) counts[3]++;
            else counts[4]++;
        }
    }
    Table t = makeTable({"分数段", "人数"});
    for (int i = 0; i < 5; ++i) addRow(t, {names[i], std::to_string(counts[i])});
    return t;
}

// 班级各科统计：平均/最高/最低/及格/不及格/及格率/已录人数
inline Table classStatsTable(const ServiceContext& c, int grade, const std::string& cls) {
    Table t = makeTable({"科目", "平均分", "最高分", "最低分", "及格人数", "不及格人数", "及格率", "已录人数"});
    const Settings& st = c.settings.get();
    const double pass = 60.0;
    for (const auto& subj : st.subjects) {
        double sum = 0.0, mx = 0.0, mn = 0.0;
        int cnt = 0, passCnt = 0, failCnt = 0;
        bool first = true;
        for (const Student& s : c.students.ofClass(grade, cls)) {
            const Score* sc = c.scores.get(s.id);
            const ScoreItem* it = sc ? sc->find(subj.name) : nullptr;
            if (!it) continue;
            double v = it->value;
            sum += v;
            ++cnt;
            if (v >= pass) ++passCnt; else ++failCnt;
            if (first) { mx = mn = v; first = false; }
            else { if (v > mx) mx = v; if (v < mn) mn = v; }
        }
        std::string avg = cnt ? util::formatNumber(sum / cnt, 2) : "-";
        std::string hi = cnt ? util::formatNumber(mx, 2) : "-";
        std::string lo = cnt ? util::formatNumber(mn, 2) : "-";
        std::string rate = cnt ? util::formatNumber(100.0 * passCnt / cnt, 2) + "%" : "-";
        addRow(t, {subj.name, avg, hi, lo, std::to_string(passCnt), std::to_string(failCnt), rate,
                   std::to_string(cnt)});
    }
    return t;
}

}  // namespace sm::biz
