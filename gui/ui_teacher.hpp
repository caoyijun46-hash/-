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

    // 分数分布：可选的科目列表（来自本班首个学生的 score.view，供选择器）
    std::vector<std::string> subjects;
    int subjIdx = -1;          // -1 = 全部科目合计
    bool subjectsLoaded = false;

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
        if (myClasses.empty()) { ImGui::SameLine(); ImGui::TextUnformatted("（未分配班级）"); }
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
        ui::pageHeader("学生管理", "");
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
            ImGui::TextUnformatted("← 点击左侧学生");
        } else {
            ImGui::Text("编辑：%s", eName.str().c_str());
            ImGui::Text("学号 %s", eId.str().c_str());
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
        ui::pageHeader("成绩录入", "");
        if (!hasClass()) { ImGui::TextUnformatted("（请先选择班级）"); return; }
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
            ImGui::TextUnformatted("← 点击左侧学生");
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

    // 取本班首个学生的成绩表，得到科目名列表（供分数分布选择器）
    void loadSubjects() {
        subjectsLoaded = true;
        if (!hasClass()) return;
        sm::Result stu = app.dispatch(token, base("teacher.students"));
        if (!stu.ok || stu.data.size() < 2) return;
        std::string firstId;
        for (size_t c = 0; c < stu.data[0].size() && stu.data[1].size() > c; ++c)
            if (stu.data[0][c] == "id") { firstId = stu.data[1][c]; break; }
        if (firstId.empty()) return;
        sm::Request r = ui::req("score.view");
        r.params["id"] = firstId;
        sm::Result sc = app.dispatch(token, r);
        if (!sc.ok) return;
        for (size_t i = 1; i < sc.data.size(); ++i) {
            if (sc.data[i].empty()) continue;
            const std::string& k = sc.data[i][0];
            if (k == "总分" || k == "平均") break;  // 科目行在前，统计行在后
            subjects.push_back(k);
        }
    }

    void reloadDistribution() {
        if (!hasClass()) return;
        sm::Request r = base("stats.distribution");
        if (subjIdx >= 0 && subjIdx < static_cast<int>(subjects.size()))
            r.params["subject"] = subjects[subjIdx];
        rvDist.set(app.dispatch(token, r));
        if (!rvDist.last.ok) toast.fromResult(rvDist.last);
    }

    void tabStats() {
        ui::pageHeader("排名与统计", "");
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
            rvRank.render("rank_tbl", 380.0f);
        } else if (sub == 1) {
            if (ImGui::Button("刷新") && hasClass()) rvStats.set(app.dispatch(token, base("teacher.stats")));
            rvStats.render("stats_tbl", 380.0f);
        } else {
            if (ImGui::Button("刷新") && hasClass()) rvDist.set(app.dispatch(token, base("stats.distribution")));
            if (rvDist.has && rvDist.last.ok && rvDist.last.data.size() > 1) {
                // 科目选择器：全部科目 / 单科。单科时统计对象是“学生”，避免多科人次混在一起看不清。
                if (!subjectsLoaded && hasClass()) loadSubjects();
                ImGui::SameLine();
                ImGui::SetNextItemWidth(160);
                const char* preview = subjIdx < 0 ? "全部科目" : subjects[subjIdx].c_str();
                if (ImGui::BeginCombo("##distSubj", preview)) {
                    if (ImGui::Selectable("全部科目", subjIdx < 0)) { subjIdx = -1; reloadDistribution(); }
                    for (int i = 0; i < static_cast<int>(subjects.size()); ++i)
                        if (ImGui::Selectable(subjects[i].c_str(), subjIdx == i)) { subjIdx = i; reloadDistribution(); }
                    ImGui::EndCombo();
                }
                int total = 0;
                for (size_t i = 1; i < rvDist.last.data.size(); ++i) {
                    try { total += std::stoi(rvDist.last.data[i][1]); } catch (...) {}
                }
                float w = ImGui::GetContentRegionAvail().x - 16.0f;
                if (w < 420.0f) w = 420.0f;
                std::string title = subjIdx < 0 ? "全部科目（人次）" : subjects[subjIdx] + "（人数）";
                ImGui::Text("分数段：%s  共 %d", title.c_str(), total);
                ui::barChart(rvDist.last.data, ImVec2(w, 300.0f));
            } else {
                rvDist.render("dist_tbl");
            }
        }
    }

    void tabIO() {
        ui::pageHeader("导入导出", "");
        static int kind = 0;
        static const char* kindsLabel[] = {"成绩单", "排名表", "学生信息", "统计报表"};
        static const char* kindsKey[] = {"scores", "ranking", "info", "stats"};
        ui::sectionLabel("导出班级数据");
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
        ImGui::Text("找到 %d 个文件", static_cast<int>(files.size()));
        if (!files.empty()) {
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##pickfile", pick >= 0 ? files[pick].c_str() : "（选择导出的文件）")) {
                for (int i = 0; i < static_cast<int>(files.size()); ++i)
                    if (ImGui::Selectable(files[i].c_str(), pick == i)) { pick = i; path.set(files[i]); }
                ImGui::EndCombo();
            }
        }
        ui::formInput("文件路径", path, "");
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
