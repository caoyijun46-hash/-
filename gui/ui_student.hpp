// ui_student.hpp — 学生视图：个人信息、成绩、学情排名、导出、登录记录、改密。
#pragma once

#include "ui_common.hpp"
#include "../core/app.hpp"

namespace ui {

struct StudentPage {
    sm::App& app;
    std::string token;
    ui::MessageBox& box;

    ui::ResultView rvInfo, rvScores, rvStats, rvLog, rvExp, rvPwd;
    bool loadedOnce = false;

    StudentPage(sm::App& a, std::string t, ui::MessageBox& b) : app(a), token(std::move(t)), box(b) {}

    void autoLoad() {
        if (loadedOnce) return;
        loadedOnce = true;
        rvInfo.set(app.dispatch(token, ui::req("person.info")));
        rvScores.set(app.dispatch(token, ui::req("score.view")));
        rvStats.set(app.dispatch(token, ui::req("stats.personal")));
    }

    void render() {
        autoLoad();
        if (ImGui::BeginTabBar("student_tabs")) {
            if (ImGui::BeginTabItem("个人信息", nullptr, ui::debugTabFlag(0))) { tabInfo(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("我的成绩", nullptr, ui::debugTabFlag(1))) { tabScores(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("学业统计", nullptr, ui::debugTabFlag(2))) { tabStats(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("导出与记录", nullptr, ui::debugTabFlag(3))) { tabExport(); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
    }

private:
    void tabInfo() {
        if (ImGui::Button("刷新个人信息"))
            rvInfo.set(app.dispatch(token, ui::req("person.info")));
        ImGui::Separator();
        rvInfo.render("info_tbl");
        ImGui::Separator();
        changePwd();
    }

    void tabScores() {
        rvScores.render("score_tbl");
    }

    void tabStats() {
        rvStats.render("stats_tbl");
    }

    void tabExport() {
        static ui::Buf subj;
        if (ImGui::Button("查看登录记录"))
            rvLog.set(app.dispatch(token, ui::req("session.loginRecords")));
        ImGui::SameLine();
        ImGui::TextDisabled("（导出个人成绩报表可保存到本地）");
        ImGui::Separator();
        ui::formInput("单科（可空=全部）", subj, false);
        if (ImGui::Button("导出个人成绩报表")) {
            sm::Request r;
            r.action = "student.export";
            if (!subj.str().empty()) r.params["subject"] = subj.str();
            rvExp.set(app.dispatch(token, r));
        }
        rvExp.render("exp_tbl");
        ImGui::Separator();
        ImGui::Text("最近登录记录");
        rvLog.render("log_tbl");
    }

    void changePwd() {
        static ui::Buf oldP, newP;
        ImGui::Text("修改密码");
        ui::formInput("旧密码", oldP, true);
        ui::formInput("新密码（≥6位）", newP, true);
        if (ImGui::Button("修改密码")) {
            sm::Request r;
            r.action = "session.changePassword";
            r.params["oldPassword"] = oldP.str();
            r.params["newPassword"] = newP.str();
            rvPwd.set(app.dispatch(token, r));
            if (rvPwd.last.ok) { oldP.set(""); newP.set(""); }
        }
        rvPwd.render("pwd_tbl");
    }
};

}  // namespace ui
