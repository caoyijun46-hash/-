// ui_admin.hpp — 管理员视图：账号、成绩、科目配置、日志、备份恢复。
#pragma once

#include <string>

#include "ui_common.hpp"
#include "../core/app.hpp"

namespace ui {

struct AdminPage {
    sm::App& app;
    std::string token;
    ui::MessageBox& box;

    // 高危操作确认
    bool confirmOpen = false;
    std::string pendingAction;
    sm::Request pendingReq;
    std::string confirmText;

    AdminPage(sm::App& a, std::string t, ui::MessageBox& b) : app(a), token(std::move(t)), box(b) {}

    bool loadedOnce = false;
    void render() {
        if (!loadedOnce) { loadedOnce = true; app.dispatch(token, ui::req("admin.listUsers")); }
        if (ImGui::BeginTabBar("admin_tabs")) {
            if (ImGui::BeginTabItem("账号管理", nullptr, ui::debugTabFlag(0))) { tabUsers(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("成绩管理", nullptr, ui::debugTabFlag(1))) { tabScores(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("科目配置", nullptr, ui::debugTabFlag(2))) { tabSubjects(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("日志", nullptr, ui::debugTabFlag(3))) { tabLogs(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("备份恢复", nullptr, ui::debugTabFlag(4))) { tabBackup(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("账号", nullptr, ui::debugTabFlag(5))) { ui::changePasswordBox(app, token); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        confirmModal();
    }

private:
    // 高危确认：弹出前缓存请求
    void askConfirm(const std::string& text, const sm::Request& r) {
        confirmText = text;
        pendingReq = r;
        confirmOpen = true;
        ImGui::OpenPopup("确认高危操作");
    }

    void confirmModal() {
        if (!confirmOpen) return;
        ImGui::SetNextWindowSize(ImVec2(360, 0), ImGuiCond_Appearing);
        if (ImGui::BeginPopupModal("确认高危操作", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextWrapped("%s", confirmText.c_str());
            ImGui::Separator();
            if (ImGui::Button("确认执行", ImVec2(120, 0))) {
                sm::Result r = app.dispatch(token, pendingReq);
                box.show("操作结果", r.ok ? (r.msg.empty() ? "完成" : r.msg) : r.msg, !r.ok);
                confirmOpen = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("取消", ImVec2(120, 0))) {
                confirmOpen = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    // ---------------- 账号 ----------------
    void tabUsers() {
        static ui::Buf kw;
        static ui::ResultView rv;
        ui::formInput("关键词", kw, false);
        if (ImGui::Button("查询账号")) {
            sm::Request r = ui::req("admin.listUsers");
            if (!kw.str().empty()) r.params["keyword"] = kw.str();
            rv.set(app.dispatch(token, r));
        }
        rv.render("users_tbl");

        ImGui::Separator();
        ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "批量创建账号（学生/教师）");
        static ui::Buf bid, bname, bphone, bgrade, bclass, bclasses, blevel;
        ui::formInput("学号/工号", bid, false);
        ui::formInput("姓名", bname, false);
        ui::formInput("手机号", bphone, false);
        ui::formInput("年级（学生）", bgrade, false);
        ui::formInput("班级（学生）", bclass, false);
        ui::formInput("班级列表（教师）", bclasses, false);
        ImGui::SameLine();
        ImGui::TextDisabled("格式 2023:1;2023:2");
        ui::formInput("角色（1学生/2教师）", blevel, false);
        if (ImGui::Button("创建账号")) {
            sm::Request r = ui::req("admin.createUsers");
            r.params["count"] = "1";
            r.params["r0.id"] = bid.str();
            r.params["r0.name"] = bname.str();
            r.params["r0.phone"] = bphone.str();
            r.params["r0.level"] = blevel.str().empty() ? "1" : blevel.str();
            if (!bgrade.str().empty()) r.params["r0.grade"] = bgrade.str();
            if (!bclass.str().empty()) r.params["r0.class"] = bclass.str();
            if (!bclasses.str().empty()) r.params["r0.classes"] = bclasses.str();
            rv.set(app.dispatch(token, r));
        }
        ImGui::Separator();
        ImGui::Text("账号操作（输入学号）");
        static ui::Buf tid;
        static ui::ResultView rvOp;
        ui::formInput("目标学号", tid, false);
        if (ImGui::Button("重置密码")) {
            sm::Request r = ui::req("admin.resetPassword");
            r.params["count"] = "1";
            r.params["r0.id"] = tid.str();
            rvOp.set(app.dispatch(token, r));
        }
        ImGui::SameLine();
        if (ImGui::Button("停用")) {
            sm::Request r = ui::req("admin.setEnabled");
            r.params["count"] = "1";
            r.params["r0.id"] = tid.str();
            r.params["r0.enabled"] = "0";
            rvOp.set(app.dispatch(token, r));
        }
        ImGui::SameLine();
        if (ImGui::Button("启用")) {
            sm::Request r = ui::req("admin.setEnabled");
            r.params["count"] = "1";
            r.params["r0.id"] = tid.str();
            r.params["r0.enabled"] = "1";
            rvOp.set(app.dispatch(token, r));
        }
        ImGui::SameLine();
        if (ImGui::Button("删除账号")) {
            sm::Request r = ui::req("admin.deleteUsers");
            r.params["count"] = "1";
            r.params["r0.id"] = tid.str();
            askConfirm("将删除账号 " + tid.str() + " 及其全部数据，确定？", r);
        }
        rvOp.render("user_op_tbl");
    }

    // ---------------- 成绩 ----------------
    void tabScores() {
        static ui::Buf id, subj, val;
        static ui::ResultView rv;
        ui::formInput("学号", id, false);
        ui::formInput("科目", subj, false);
        ui::formInput("分数", val, false);
        if (ImGui::Button("录入/修改")) {
            sm::Request r = ui::req("admin.setScore");
            r.params["id"] = id.str();
            r.params["subject"] = subj.str();
            r.params["value"] = val.str();
            rv.set(app.dispatch(token, r));
        }
        ImGui::SameLine();
        if (ImGui::Button("删除该科成绩")) {
            sm::Request r = ui::req("admin.delScore");
            r.params["id"] = id.str();
            r.params["subject"] = subj.str();
            askConfirm("删除学生 " + id.str() + " 的 " + subj.str() + " 成绩？", r);
        }
        rv.render("admin_score_tbl");
    }

    // ---------------- 科目 ----------------
    void tabSubjects() {
        static ui::ResultView rv;
        static bool loaded = false;
        if (!loaded) { loaded = true; rv.set(app.dispatch(token, ui::req("admin.subject.list"))); }
        if (ImGui::Button("刷新科目列表")) rv.set(app.dispatch(token, ui::req("admin.subject.list")));
        rv.render("subj_tbl");

        ImGui::Separator();
        ui::formInput("科目名", gSubjName, false);
        ui::formInput("最低分", gSubjMin, false);
        ui::formInput("最高分", gSubjMax, false);
        ui::formInput("学分", gSubjCr, false);
        bool changed = false;
        if (ImGui::Button("新增科目")) { rv.set(app.dispatch(token, subjReq("admin.subject.add"))); changed = true; }
        ImGui::SameLine();
        if (ImGui::Button("修改科目")) { rv.set(app.dispatch(token, subjReq("admin.subject.edit"))); changed = true; }
        ImGui::SameLine();
        if (ImGui::Button("删除科目")) {
            sm::Request r = ui::req("admin.subject.del");
            r.params["name"] = gSubjName.str();
            askConfirm("删除科目 " + gSubjName.str() + " 会删除全部学生的该科成绩，确定？", r);
        }
        (void)changed;
    }
    sm::Request subjReq(const char* action) {
        sm::Request r = ui::req(action);
        r.params["name"] = gSubjName.str();
        if (!gSubjMin.str().empty()) r.params["min"] = gSubjMin.str();
        if (!gSubjMax.str().empty()) r.params["max"] = gSubjMax.str();
        if (!gSubjCr.str().empty()) r.params["credit"] = gSubjCr.str();
        return r;
    }

    // ---------------- 日志 ----------------
    void tabLogs() {
        static ui::Buf kw;
        static ui::ResultView rv;
        static bool loaded = false;
        if (!loaded) { loaded = true; rv.set(app.dispatch(token, ui::req("admin.logs.query"))); }

        ui::formInput("关键词", kw, false);
        if (ImGui::Button("查询日志")) {
            sm::Request r = ui::req("admin.logs.query");
            if (!kw.str().empty()) r.params["keyword"] = kw.str();
            rv.set(app.dispatch(token, r));
        }
        ImGui::SameLine();
        if (ImGui::Button("导出日志")) rv.set(app.dispatch(token, ui::req("admin.logs.export")));
        ImGui::SameLine();
        if (ImGui::Button("清空日志")) askConfirm("将清空全部日志（清除动作本身仍会记录），确定？", ui::req("admin.logs.clear"));
        ui::renderResultReversed(rv, "logs_tbl");
    }

    // ---------------- 备份 ----------------
    void tabBackup() {
        static ui::ResultView rv;
        static bool loaded = false;
        if (!loaded) { loaded = true; rv.set(app.dispatch(token, ui::req("admin.backupList"))); }
        if (ImGui::Button("立即备份")) rv.set(app.dispatch(token, ui::req("admin.backup")));
        ImGui::SameLine();
        if (ImGui::Button("刷新备份列表")) rv.set(app.dispatch(token, ui::req("admin.backupList")));
        rv.render("backup_tbl");

        static ui::Buf path;
        ImGui::Separator();
        ui::formInput("备份目录路径", path, false);
        if (ImGui::Button("恢复此备份")) {
            sm::Request r = ui::req("admin.restore");
            r.params["path"] = path.str();
            askConfirm("恢复备份 " + path.str() + " 将覆盖当前全部数据，确定？", r);
        }
    }

public:
    // 科目输入缓存（供 tabSubjects 与 subjReq 共享）
    static ui::Buf gSubjName, gSubjMin, gSubjMax, gSubjCr;
};

inline ui::Buf AdminPage::gSubjName;
inline ui::Buf AdminPage::gSubjMin;
inline ui::Buf AdminPage::gSubjMax;
inline ui::Buf AdminPage::gSubjCr;

}  // namespace ui
