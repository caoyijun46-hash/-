// ui_student.hpp — 学生视图：概览（信息卡）、我的成绩、学业分析、账号（导出/登录记录）。
#pragma once

#include <string>

#include "ui_common.hpp"
#include "../core/app.hpp"

namespace ui {

struct StudentPage {
    sm::App& app;
    std::string token;
    ui::Toast& toast;

    ui::ResultView rvInfo, rvScores, rvStats, rvLog;
    bool loadedOnce = false;

    StudentPage(sm::App& a, std::string t, ui::Toast& tt) : app(a), token(std::move(t)), toast(tt) {}

    void autoLoad() {
        if (loadedOnce) return;
        loadedOnce = true;
        rvInfo.set(app.dispatch(token, ui::req("person.info")));
        rvScores.set(app.dispatch(token, ui::req("score.view")));
        rvStats.set(app.dispatch(token, ui::req("stats.personal")));
        rvLog.set(app.dispatch(token, ui::req("session.loginRecords")));
    }

    void render() {
        autoLoad();
        if (ImGui::BeginTabBar("student_tabs")) {
            if (ImGui::BeginTabItem("概览", nullptr, ui::debugTabFlag(0))) { tabOverview(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("我的成绩", nullptr, ui::debugTabFlag(1))) { tabScores(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("学业分析", nullptr, ui::debugTabFlag(2))) { tabStats(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("账号", nullptr, ui::debugTabFlag(3))) { tabAccount(); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        ui::tabSwitchHint(4);
    }

private:
    static std::string field(const sm::Table& t, const std::string& key) {
        for (size_t i = 1; i < t.size(); ++i)
            if (t[i].size() >= 2 && t[i][0] == key) return t[i][1];
        return "";
    }

    void tabOverview() {
        ui::pageHeader("我的信息", "备案信息仅供查看，如需修改请联系老师");
        const auto& t = rvInfo.last.data;
        if (!rvInfo.has || !rvInfo.last.ok || t.size() < 2) { ImGui::TextDisabled("（暂无数据）"); return; }
        std::string name = field(t, "name"), id = field(t, "id");
        ImGui::TextColored(ImVec4(0.95f, 0.95f, 1, 1), "%s", name.c_str());
        ImGui::SameLine();
        std::string cls = field(t, "grade") + "级" + field(t, "class") + "班";
        ImGui::TextDisabled("  %s · %s · 学生", id.c_str(), cls.c_str());
        ImGui::Spacing();
        if (ImGui::BeginTable("card", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp)) {
            auto row = [](const char* k, const std::string& v) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", k);
                ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(v.c_str());
            };
            row("学号", id);
            row("姓名", name);
            row("性别", field(t, "gender"));
            row("手机号", field(t, "phone"));
            row("年级", field(t, "grade") + "级");
            row("班级", field(t, "class") + "班");
            ImGui::EndTable();
        }
        ImGui::Spacing();
        ImGui::TextDisabled("成绩摘要见「我的成绩」，排名与绩点见「学业分析」。");
    }

    void tabScores() {
        ui::pageHeader("我的成绩", "各科成绩，未录入显示为 -");
        rvScores.render("score_tbl", 400.0f);
    }

    void tabStats() {
        ui::pageHeader("学业分析", "绩点、总分/平均与各科在班级中的名次");
        rvStats.render("stats_tbl", 400.0f);
        ImGui::Spacing();
        ImGui::TextDisabled("说明：绩点不参与班级排名；未录入的科目不参与该科排名。");
    }

    void tabAccount() {
        ui::pageHeader("账号", "导出成绩单、查看登录记录；修改密码见右上角「用户」菜单");
        static ui::Buf subj;
        ui::sectionLabel("导出个人成绩报表");
        ImGui::TextDisabled("导出到程序目录 exports/student/，成功后路径自动复制到剪贴板");
        ui::formInput("单科（留空=全部）", subj, "如 数学，留空导出全部");
        if (ImGui::Button("导出")) {
            sm::Request r = ui::req("student.export");
            if (!subj.empty()) r.params["subject"] = subj.str();
            sm::Result res = app.dispatch(token, r);
            if (res.ok && res.data.size() > 1 && !res.data[1].empty()) {
                std::string path = res.data[1][0];
                toast.push("已导出：" + path, false);
                ImGui::SetClipboardText(path.c_str());
            } else {
                toast.fromResult(res);
            }
        }
        ui::sectionLabel("最近登录记录");
        if (ImGui::Button("刷新")) rvLog.set(app.dispatch(token, ui::req("session.loginRecords")));
        rvLog.render("log_tbl", 260.0f);
    }
};

}  // namespace ui
