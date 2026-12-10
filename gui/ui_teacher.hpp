// ui_teacher.hpp — 教师视图：学生管理（点行填充）、成绩录入、排名与统计、导入导出。
#pragma once

#include <algorithm>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "ui_common.hpp"
#include "ui_chart.hpp"
#include "../core/app.hpp"

namespace ui {

struct TeacherPage {
    sm::App& app;
    std::string token;
    ui::Toast& toast;

    int grade = 0;
    std::string cls;
    std::vector<std::pair<int, std::string>> myClasses;

    ui::ResultView rvStudents, rvScores, rvScoreBoard;
    bool scoreLoaded = false;
    ui::ResultView rvRank, rvStats, rvDist;
    bool loadedOnce = false;

    // 选中行
    int selStudent = -1;          // rvStudents.data 的行号（1 起）
    ui::Buf eId, eName, ePhone;
    int eGender = 0;

    TeacherPage(sm::App& a, std::string t, ui::Toast& tt) : app(a), token(std::move(t)), toast(tt) {
        loadClasses();
    }

    void loadClasses() {
        sm::Result res = app.dispatch(token, ui::req("person.info"));
        myClasses.clear();
        if (!res.ok) return;
        for (size_t i = 1; i < res.data.size(); ++i)
            if (res.data[i][0] == "classes")
                for (auto& piece : split(res.data[i][1], ';')) parseOne(piece);  // "2023:1;2023:2"
        if (!myClasses.empty() && cls.empty()) { grade = myClasses[0].first; cls = myClasses[0].second; }
    }
    static std::vector<std::string> split(const std::string& s, char sep) {
        std::vector<std::string> out; std::string cur;
        for (char c : s) { if (c == sep) { out.push_back(cur); cur.clear(); } else cur.push_back(c); }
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
        ImGui::TextUnformatted("当前班级：");
        ImGui::SameLine();
        std::string preview = hasClass() ? classLabel(grade, cls) : "（未选择）";
        ImGui::SetNextItemWidth(240.0f);
        if (ImGui::BeginCombo("##class", preview.c_str())) {
            for (auto& c : myClasses) {
                bool sel = (c.first == grade && c.second == cls);
                if (ImGui::Selectable(classLabel(c.first, c.second).c_str(), sel)) {
                    if (!sel) { loadedOnce = false; scoreLoaded = false; selStudent = -1; }
                    grade = c.first; cls = c.second;
                }
            }
            ImGui::EndCombo();
        }
        if (myClasses.empty()) { ImGui::SameLine(); ImGui::TextDisabled("（未分配班级，请联系管理员）"); }
    }

    sm::Request base(const char* action) const {
        sm::Request r = ui::req(action);
        if (hasClass()) { r.params["grade"] = std::to_string(grade); r.params["class"] = cls; }
        return r;
    }

    void render() {
        classSelector();
        ImGui::Separator();
        if (!loadedOnce && hasClass()) {
            loadedOnce = true;
            refreshStudents(true);
        }
        if (ImGui::BeginTabBar("teacher_tabs")) {
            if (ImGui::BeginTabItem("学生管理", nullptr, ui::debugTabFlag(0))) { tabStudents(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("成绩录入", nullptr, ui::debugTabFlag(1))) { tabScores(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("排名与统计", nullptr, ui::debugTabFlag(2))) { tabStats(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("导入导出", nullptr, ui::debugTabFlag(3))) { tabIO(); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        ui::tabSwitchHint(4);
    }

private:
    void refreshStudents(bool silent) {
        rvStudents.set(app.dispatch(token, base("teacher.students")));
        if (!silent) toast.fromResult(rvStudents.last);
        selStudent = -1;
    }

    // 根据学生表列名取值
    static std::string cell(const sm::Table& t, int row, const std::string& key) {
        if (row <= 0 || row >= static_cast<int>(t.size())) return "";
        for (size_t c = 0; c < t[0].size() && c < t[row].size(); ++c)
            if (t[0][c] == key) return t[row][c];
        return "";
    }

    void tabStudents() {
        ui::pageHeader("学生管理", "点击表格中某一行，可在右侧编辑其信息");
        static ui::Buf kw;
        ImGui::TextUnformatted("检索"); ImGui::SameLine(80);
        ImGui::SetNextItemWidth(240);
        ImGui::InputTextWithHint("##kw", "学号或姓名", kw.data, sizeof(kw.data));
        ImGui::SameLine();
        if (ImGui::Button("查询") && hasClass()) {
            sm::Request r = base("teacher.students");
            if (!kw.empty()) r.params["keyword"] = kw.str();
            rvStudents.set(app.dispatch(token, r));
            if (!rvStudents.last.ok) toast.fromResult(rvStudents.last);
        }
        ImGui::SameLine();
        if (ImGui::Button("刷新") && hasClass()) refreshStudents(false);

        float listW = ImGui::GetContentRegionAvail().x * 0.56f;
        ImGui::BeginChild("##stuList", ImVec2(listW, 380), true);
        int clicked = ui::renderSelectableTable(rvStudents.last.data, "stu_tbl", selStudent, 360.0f);
        if (clicked > 0 && clicked != selStudent) {
            selStudent = clicked;
            const auto& t = rvStudents.last.data;
            eId.set(cell(t, clicked, "id"));
            eName.set(cell(t, clicked, "name"));
            ePhone.set(cell(t, clicked, "phone"));
            eGender = (cell(t, clicked, "gender") == "女") ? 1 : 0;
        }
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("##stuEdit", ImVec2(0, 380), true);
        if (selStudent <= 0) {
            ImGui::TextDisabled("← 点击左侧任意学生进行编辑");
        } else {
            ImGui::Text("编辑：%s", eName.str().c_str());
            ImGui::TextDisabled("学号 %s", eId.str().c_str());
            ImGui::Separator();
            // 姓名/手机号仅填即改；性别下拉按当前值预填，仅改时提交差异
            ui::formInput("姓名", eName);
            ui::formCombo("性别", &eGender, {"男", "女"});
            ui::formInput("手机号", ePhone, "11 位数字");
            ImGui::Spacing();
            if (ImGui::Button("保存修改")) {
                const auto& t = rvStudents.last.data;
                std::string origGender = cell(t, selStudent, "gender");
                std::string curGender = (eGender == 0) ? "男" : "女";
                if (!eName.empty() && eName.str().find_first_not_of(" \t") == std::string::npos)
                    toast.push("姓名不能为空", true);
                else {
                    sm::Request r = ui::req("teacher.editStudent");
                    r.params["id"] = eId.str();
                    if (!eName.empty()) r.params["name"] = eName.str();
                    if (!ePhone.empty()) r.params["phone"] = ePhone.str();
                    if (curGender != origGender) r.params["gender"] = curGender;  // 仅改时提交
                    sm::Result res = app.dispatch(token, r);
                    toast.fromResult(res);
                    if (res.ok) refreshStudents(true);
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("取消")) selStudent = -1;
        }
        ImGui::EndChild();
    }

    void tabScores() {
        ui::pageHeader("成绩录入", "先点左侧学生，再在右侧为该生录入/修改/删除各科成绩");
        if (!hasClass()) { ImGui::TextDisabled("（请先在顶部选择班级）"); return; }
        // 班级成绩总表（点行选中学生）
        if (!scoreLoaded) {
            scoreLoaded = true;
            rvScoreBoard.set(app.dispatch(token, base("teacher.ranking")));
        }
        if (ImGui::Button("刷新成绩表")) rvScoreBoard.set(app.dispatch(token, base("teacher.ranking")));
        float listW = ImGui::GetContentRegionAvail().x * 0.6f;
        // 两栏同高，随窗口自适应，避免底部表单被裁掉（留出底部提示行 + 子窗口内边距）
        float panelH = ImGui::GetContentRegionAvail().y - 74.0f;
        if (panelH < 360.0f) panelH = 360.0f;
        ImGui::BeginChild("##board", ImVec2(listW, panelH), true);
        const auto& bt = rvScoreBoard.last.data;
        int clicked = ui::renderSelectableTable(bt, "scoreboard", selStudent, panelH - 20.0f);
        if (clicked > 0 && clicked != selStudent) {
            selStudent = clicked;
            eId.set(cell(bt, clicked, "id"));
            sm::Request r = ui::req("score.view");
            r.params["id"] = eId.str();
            rvScores.set(app.dispatch(token, r));
        }
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("##editor", ImVec2(0, panelH), true);
        if (selStudent <= 0) {
            ImGui::TextDisabled("← 点击左侧学生，编辑其成绩");
        } else {
            ImGui::Text("学生：%s", eId.str().c_str());
            ImGui::Separator();
            // 成绩表占剩余高度减去表单区（约 210px）
            float sheetH = panelH - 230.0f;
            if (sheetH < 120.0f) sheetH = 120.0f;
            rvScores.render("score_edit_tbl", sheetH);
            ImGui::Separator();
            static ui::Buf subj, val;
            ui::formInput("科目", subj, "如 语文");
            ui::formInput("分数", val, "0-100");
            if (ImGui::Button("录入/修改")) {
                sm::Request r = ui::req("teacher.setScore");
                r.params["id"] = eId.str(); r.params["subject"] = subj.str(); r.params["value"] = val.str();
                sm::Result res = app.dispatch(token, r);
                toast.fromResult(res);
                if (res.ok) { reloadBoardAndSheet(); }
            }
            ImGui::SameLine();
            if (ui::dangerButton("删除该科")) {
                sm::Request r = ui::req("teacher.delScore");
                r.params["id"] = eId.str(); r.params["subject"] = subj.str();
                sm::Result res = app.dispatch(token, r);
                toast.fromResult(res);
                if (res.ok) { reloadBoardAndSheet(); }
            }
        }
        ImGui::EndChild();
    }
    void reloadBoardAndSheet() {
        rvScoreBoard.set(app.dispatch(token, base("teacher.ranking")));
        if (!eId.empty()) {
            sm::Request r = ui::req("score.view");
            r.params["id"] = eId.str();
            rvScores.set(app.dispatch(token, r));
        }
    }

    void tabStats() {
        ui::pageHeader("排名与统计", "切换子视图查看排名 / 各科统计 / 分数分布");
        static int sub = [] { const char* e = std::getenv("SM_SUB"); return e ? std::atoi(e) : 0; }();
        static bool subLoaded[3] = {false, false, false};
        auto loadSub = [&](int i) {
            if (!hasClass()) return;
            if (i == 0) rvRank.set(app.dispatch(token, base("teacher.ranking")));
            else if (i == 1) rvStats.set(app.dispatch(token, base("teacher.stats")));
            else rvDist.set(app.dispatch(token, base("stats.distribution")));
        };
        if (!subLoaded[sub]) { subLoaded[sub] = true; loadSub(sub); }
        const char* subs[] = {"总分排名", "各科统计", "分数分布"};
        for (int i = 0; i < 3; ++i) {
            if (i) ImGui::SameLine();
            // 注意：按钮按下会改 sub，Push/Pop 必须用同一帧的同一个布尔值配对
            const bool pushed = (sub == i);
            if (pushed) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.30f, 0.50f, 0.75f, 1));
            if (ImGui::Button(subs[i])) {
                sub = i;
                if (!hasClass()) { /* noop */ }
                else if (i == 0) rvRank.set(app.dispatch(token, base("teacher.ranking")));
                else if (i == 1) rvStats.set(app.dispatch(token, base("teacher.stats")));
                else rvDist.set(app.dispatch(token, base("stats.distribution")));
            }
            if (pushed) ImGui::PopStyleColor();
        }
        ImGui::Separator();
        if (sub == 0) {
            static int order = 0;
            static ui::Buf subj;
            ImGui::TextUnformatted("科目"); ImGui::SameLine(70); ImGui::SetNextItemWidth(160);
            ImGui::InputTextWithHint("##subj", "留空=总分", subj.data, sizeof(subj.data));
            ImGui::SameLine(); ImGui::SetNextItemWidth(100);
            if (ImGui::BeginCombo("##order", order == 0 ? "降序" : "升序")) {
                if (ImGui::Selectable("降序", order == 0)) order = 0;
                if (ImGui::Selectable("升序", order == 1)) order = 1;
                ImGui::EndCombo();
            }
            if (ImGui::Button("生成排名") && hasClass()) {
                sm::Request r = base("teacher.ranking");
                if (!subj.empty()) r.params["subject"] = subj.str();
                r.params["order"] = order == 0 ? "desc" : "asc";
                rvRank.set(app.dispatch(token, r));
                if (!rvRank.last.ok) toast.fromResult(rvRank.last);
            }
            ImGui::TextDisabled("班级：%s", hasClass() ? classLabel(grade, cls).c_str() : "未选择");
            rvRank.render("rank_tbl", 380.0f);
        } else if (sub == 1) {
            if (ImGui::Button("刷新") && hasClass()) rvStats.set(app.dispatch(token, base("teacher.stats")));
            ImGui::TextDisabled("班级：%s", hasClass() ? classLabel(grade, cls).c_str() : "未选择");
            rvStats.render("stats_tbl", 380.0f);
        } else {
            if (ImGui::Button("刷新") && hasClass()) rvDist.set(app.dispatch(token, base("stats.distribution")));
            if (rvDist.has && rvDist.last.ok && rvDist.last.data.size() > 1) {
                float w = ImGui::GetContentRegionAvail().x - 16.0f;
                if (w < 640.0f) w = 640.0f;
                float half = (w - 12.0f) * 0.5f;
                ImGui::BeginGroup(); ImGui::Text("分数段柱状图"); ui::barChart(rvDist.last.data, ImVec2(half, 210)); ImGui::EndGroup();
                ImGui::SameLine();
                ImGui::BeginGroup(); ImGui::Text("分数段分布（人次）"); ui::distributionBar(rvDist.last.data, ImVec2(half, 120)); ImGui::EndGroup();
            } else {
                rvDist.render("dist_tbl");
            }
        }
    }

    void tabIO() {
        ui::pageHeader("导入导出", "导出可原样再导入，形成闭环");
        static int kind = 0;
        static const char* kindsLabel[] = {"成绩单", "排名表", "学生信息", "统计报表"};
        static const char* kindsKey[] = {"scores", "ranking", "info", "stats"};
        ui::sectionLabel("导出班级数据");
        ImGui::TextDisabled("导出到 exports/teacher/，成功后路径自动复制到剪贴板");
        ui::formCombo("导出类型", &kind, {kindsLabel[0], kindsLabel[1], kindsLabel[2], kindsLabel[3]});
        if (ImGui::Button("导出") && hasClass()) {
            sm::Request r = base("teacher.export");
            r.params["kind"] = kindsKey[kind];
            sm::Result res = app.dispatch(token, r);
            if (res.ok && res.data.size() > 1 && !res.data[1].empty()) {
                std::string path = res.data[1][0];
                toast.push("已导出：" + path, false);
                ImGui::SetClipboardText(path.c_str());
            } else toast.fromResult(res);
        }
        ui::sectionLabel("批量导入成绩");
        ImGui::TextDisabled("格式：id|name|科目1|科目2|...（与导出的成绩单一致），任一行出错则整批不写入");
        static ui::Buf path;
        // 从已导出文件里选，避免手打路径
        static std::vector<std::string> files;
        static int pick = -1;
        if (ImGui::Button("扫描 exports/")) {
            files.clear();
            std::error_code ec;
            for (auto it = std::filesystem::recursive_directory_iterator("exports", ec);
                 !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
                if (it->is_regular_file(ec)) files.push_back(it->path().generic_string());
            }
            std::sort(files.begin(), files.end());
            pick = -1;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("找到 %d 个文件", static_cast<int>(files.size()));
        if (!files.empty()) {
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##pickfile", pick >= 0 ? files[pick].c_str() : "（选择导出的文件）")) {
                for (int i = 0; i < static_cast<int>(files.size()); ++i)
                    if (ImGui::Selectable(files[i].c_str(), pick == i)) { pick = i; path.set(files[i]); }
                ImGui::EndCombo();
            }
        }
        ui::formInput("文件路径", path, "如 exports/teacher/scores_20231_xxx.txt");
        if (ImGui::Button("导入") && hasClass()) {
            sm::Request r = base("teacher.import");
            r.params["file"] = path.str();
            sm::Result res = app.dispatch(token, r);
            if (res.ok) toast.push(res.msg.empty() ? "导入完成" : res.msg, false);
            else { toast.push(res.msg, true); rvStudents.set(res); }
        }
    }
};

}  // namespace ui
