// ui_teacher.hpp — 教师视图：班级选择、学生管理、成绩、排名统计、导出导入。
#pragma once

#include <string>
#include <vector>

#include "ui_common.hpp"
#include "ui_chart.hpp"
#include "../core/app.hpp"

namespace ui {

struct TeacherPage {
    sm::App& app;
    std::string token;
    ui::MessageBox& box;

    int grade = 0;
    std::string cls;
    std::vector<std::pair<int, std::string>> myClasses;

    ui::ResultView rvStudents, rvEdit, rvScores, rvRank, rvStats, rvDist, rvExp, rvImp;
    bool loadedOnce = false;

    TeacherPage(sm::App& a, std::string t, ui::MessageBox& b) : app(a), token(std::move(t)), box(b) {
        loadClasses();
    }

    void loadClasses() {
        sm::Result res = app.dispatch(token, ui::req("person.info"));
        myClasses.clear();
        if (!res.ok) return;
        for (size_t i = 1; i < res.data.size(); ++i) {
            if (res.data[i][0] == "classes") {
                for (auto& piece : split(res.data[i][1], ';')) parseOne(piece);  // "2023:1;2023:2"
            }
        }
        if (!myClasses.empty() && cls.empty()) { grade = myClasses[0].first; cls = myClasses[0].second; }
    }
    static std::vector<std::string> split(const std::string& s, char sep) {
        std::vector<std::string> out;
        std::string cur;
        for (char c : s) {
            if (c == sep) { out.push_back(cur); cur.clear(); }
            else cur.push_back(c);
        }
        if (!cur.empty()) out.push_back(cur);
        return out;
    }
    void parseOne(const std::string& piece) {
        auto colon = piece.find(':');
        if (colon == std::string::npos) return;
        int g = 0;
        try { g = std::stoi(piece.substr(0, colon)); } catch (...) { return; }
        std::string c = piece.substr(colon + 1);
        if (!c.empty()) myClasses.emplace_back(g, c);
    }

    bool hasClass() const { return !cls.empty() && grade != 0; }
    std::string classLabel(int g, const std::string& c) const {
        return std::to_string(g) + "级" + c + "班";
    }

    void classSelector() {
        ImGui::Text("当前班级：");
        ImGui::SameLine();
        std::string preview = hasClass() ? classLabel(grade, cls) : "（未选择）";
        ImGui::SetNextItemWidth(260.0f);
        if (ImGui::BeginCombo("##class", preview.c_str())) {
            for (auto& c : myClasses) {
                std::string label = classLabel(c.first, c.second);
                bool sel = (c.first == grade && c.second == cls);
                if (ImGui::Selectable(label.c_str(), sel)) {
                    if (!sel) loadedOnce = false;  // 换班后重新拉数据
                    grade = c.first;
                    cls = c.second;
                }
            }
            ImGui::EndCombo();
        }
        if (myClasses.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("（未分配班级，请联系管理员）");
        }
    }

    sm::Request base(const char* action) const {
        sm::Request r = ui::req(action);
        if (hasClass()) { r.params["grade"] = std::to_string(grade); r.params["class"] = cls; }
        return r;
    }

    void render() {
        classSelector();
        if (!loadedOnce && hasClass()) {
            loadedOnce = true;
            rvStudents.set(app.dispatch(token, base("teacher.students")));
        }
        ImGui::Separator();
        if (ImGui::BeginTabBar("teacher_tabs")) {
            if (ImGui::BeginTabItem("学生管理", nullptr, ui::debugTabFlag(0))) { tabStudents(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("成绩录入", nullptr, ui::debugTabFlag(1))) { tabScores(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("排名与统计", nullptr, ui::debugTabFlag(2))) { tabStats(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("导入导出", nullptr, ui::debugTabFlag(3))) { tabIO(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("账号", nullptr, ui::debugTabFlag(4))) { ui::changePasswordBox(app, token); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
    }

private:
    void tabStudents() {
        static ui::Buf kw;
        ui::formInput("关键词（学号/姓名）", kw, false);
        if (ImGui::Button("查询") && hasClass()) {
            sm::Request r = base("teacher.students");
            if (!kw.str().empty()) r.params["keyword"] = kw.str();
            rvStudents.set(app.dispatch(token, r));
        }
        ImGui::SameLine();
        if (ImGui::Button("刷新全部")) rvStudents.set(app.dispatch(token, base("teacher.students")));
        rvStudents.render("stu_tbl");

        ImGui::Separator();
        ImGui::Text("编辑学生信息（输入学号后修改，姓名/手机号仅填即改）");
        static ui::Buf id, name, phone;
        static int genderIdx = 0;
        const char* genders[] = {"男", "女"};
        ui::formInput("学号", id, false);
        ui::formInput("姓名", name, false);
        ui::formCombo("性别", genders[genderIdx], {"男", "女"}, &genderIdx);
        ui::formInput("手机号", phone, false);
        if (ImGui::Button("保存修改") && hasClass()) {
            sm::Request r = ui::req("teacher.editStudent");
            r.params["id"] = id.str();
            if (!name.str().empty()) r.params["name"] = name.str();
            r.params["gender"] = genders[genderIdx];
            if (!phone.str().empty()) r.params["phone"] = phone.str();
            rvEdit.set(app.dispatch(token, r));
        }
        rvEdit.render("edit_tbl");
    }

    void tabScores() {
        static ui::Buf id, subj, val;
        ui::formInput("学号", id, false);
        ui::formInput("科目", subj, false);
        ui::formInput("分数", val, false);
        if (ImGui::Button("录入/修改") && hasClass()) {
            sm::Request r = ui::req("teacher.setScore");
            r.params["id"] = id.str();
            r.params["subject"] = subj.str();
            r.params["value"] = val.str();
            rvScores.set(app.dispatch(token, r));
        }
        ImGui::SameLine();
        if (ImGui::Button("删除该科") && hasClass()) {
            sm::Request r = ui::req("teacher.delScore");
            r.params["id"] = id.str();
            r.params["subject"] = subj.str();
            rvScores.set(app.dispatch(token, r));
        }
        rvScores.render("score_tbl");
    }

    void tabStats() {
        static int orderIdx = 0;
        static bool statsLoaded = false;
        static ui::Buf subj;
        if (!statsLoaded && hasClass()) {
            statsLoaded = true;
            rvRank.set(app.dispatch(token, base("teacher.ranking")));
            rvStats.set(app.dispatch(token, base("teacher.stats")));
            rvDist.set(app.dispatch(token, base("stats.distribution")));
        }
        ui::formInput("排名科目（空=总分）", subj, false);
        ui::formCombo("排序", orderIdx == 0 ? "降序" : "升序", {"降序", "升序"}, &orderIdx);
        if (ImGui::Button("生成排名") && hasClass()) {
            sm::Request r = base("teacher.ranking");
            if (!subj.str().empty()) r.params["subject"] = subj.str();
            r.params["order"] = orderIdx == 0 ? "desc" : "asc";
            rvRank.set(app.dispatch(token, r));
        }
        rvRank.render("rank_tbl", 200.0f);
        ImGui::Separator();
        if (ImGui::Button("班级各科统计") && hasClass()) rvStats.set(app.dispatch(token, base("teacher.stats")));
        ImGui::SameLine();
        if (ImGui::Button("分数段分布") && hasClass()) rvDist.set(app.dispatch(token, base("stats.distribution")));
        rvStats.render("stats_tbl", 200.0f);
        if (rvDist.has && rvDist.last.ok && rvDist.last.data.size() > 1) {
            ImGui::Separator();
            float w = ImGui::GetContentRegionAvail().x - 16.0f;
            if (w < 640.0f) w = 640.0f;
            float half = (w - 12.0f) * 0.5f;
            ImGui::BeginGroup();
            ImGui::Text("分数段柱状图");
            ui::barChart(rvDist.last.data, ImVec2(half, 210));
            ImGui::EndGroup();
            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::Text("分数段占比饼图");
            ui::pieChart(rvDist.last.data, ImVec2(half, 210));
            ImGui::EndGroup();
        } else {
            rvDist.render("dist_tbl");
        }
    }

    void tabIO() {
        static int kindIdx = 0;
        static const char* kindsLabel[] = {"成绩单", "排名表", "学生信息", "统计报表"};
        static const char* kindsKey[] = {"scores", "ranking", "info", "stats"};
        static ui::Buf path;
        ImGui::Text("导出班级数据");
        ui::formCombo("导出类型", kindsLabel[kindIdx], {"成绩单", "排名表", "学生信息", "统计报表"}, &kindIdx);
        if (ImGui::Button("导出") && hasClass()) {
            sm::Request r = base("teacher.export");
            r.params["kind"] = kindsKey[kindIdx];
            rvExp.set(app.dispatch(token, r));
        }
        rvExp.render("io_exp_tbl");
        ImGui::Separator();
        ImGui::Text("批量导入成绩（填写导出文件路径即可闭环导入）");
        ui::formInput("文件路径", path, false);
        if (ImGui::Button("导入") && hasClass()) {
            sm::Request r = base("teacher.import");
            r.params["file"] = path.str();
            rvImp.set(app.dispatch(token, r));
        }
        rvImp.render("io_imp_tbl");
    }
};

}  // namespace ui
