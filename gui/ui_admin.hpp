// ui_admin.hpp — 管理员视图：账号（列表+新建弹窗）、成绩、科目、日志、备份恢复。
#pragma once

#include <string>

#include "ui_common.hpp"
#include "../core/app.hpp"

namespace ui {

struct AdminPage {
    sm::App& app;
    std::string token;
    ui::Toast& toast;

    ui::ResultView rvUsers, rvSubjects, rvLogs, rvBackups;
    bool loadedUsers = false, loadedSubjects = false, loadedLogs = false, loadedBackups = false;

    bool confirmOpen = false;
    std::string confirmText;
    sm::Request pendingReq;

    bool createOpen = false;
    ui::Buf cId, cName, cPhone, cGrade, cClass, cClasses, cPwd;
    int cRole = 0;
    int cGender = 0;

    AdminPage(sm::App& a, std::string t, ui::Toast& tt) : app(a), token(std::move(t)), toast(tt) {}

    void render() {
        if (ImGui::BeginTabBar("admin_tabs")) {
            if (ImGui::BeginTabItem("账号", nullptr, ui::debugTabFlag(0))) { tabUsers(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("成绩", nullptr, ui::debugTabFlag(1))) { tabScores(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("科目", nullptr, ui::debugTabFlag(2))) { tabSubjects(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("日志", nullptr, ui::debugTabFlag(3))) { tabLogs(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("备份恢复", nullptr, ui::debugTabFlag(4))) { tabBackup(); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        ui::tabSwitchHint(5);
        confirmModal();
        createModal();
    }

private:
    void askConfirm(const std::string& text, const sm::Request& r) {
        confirmText = text;
        pendingReq = r;
        confirmOpen = true;
        // 不在此处 OpenPopup：本函数在子窗口 ID 栈内调用，与 confirmModal 的 ID 栈不一致，
        // 会导致弹窗 ID 不匹配而不显示。改为在 confirmModal 内统一 Open。
    }
    void confirmModal() {
        if (!confirmOpen) return;
        if (!ImGui::IsPopupOpen("确认操作")) ImGui::OpenPopup("确认操作");
        if (ImGui::BeginPopupModal("确认操作", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextWrapped("%s", confirmText.c_str());
            ImGui::Separator();
            if (ui::dangerButton("确认执行")) {
                sm::Result r = app.dispatch(token, pendingReq);
                toast.fromResult(r);
                confirmOpen = false;
                ImGui::CloseCurrentPopup();
                // 写操作成功后刷新对应列表
                if (r.ok) refreshAfterWrite(pendingReq.action);
            }
            ImGui::SameLine();
            if (ImGui::Button("取消")) { confirmOpen = false; ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
        }
    }
    void refreshAfterWrite(const std::string& action) {
        if (action.rfind("admin.subject", 0) == 0) rvSubjects.set(app.dispatch(token, ui::req("admin.subject.list")));
        else if (action.rfind("admin.deleteUsers", 0) == 0 || action.rfind("admin.setEnabled", 0) == 0)
            rvUsers.set(app.dispatch(token, ui::req("admin.listUsers")));
        else if (action.rfind("admin.backup", 0) == 0) rvBackups.set(app.dispatch(token, ui::req("admin.backupList")));
        else if (action == "admin.logs.clear") rvLogs.set(app.dispatch(token, ui::req("admin.logs.query")));
    }

    // ---------------- 账号 ----------------
    void tabUsers() {
        ui::pageHeader("账号管理", "账号由管理员统一创建；本人账号不可删除/停用");
        static ui::Buf kw;
        static int levelFilter = 0;
        if (!loadedUsers) { loadedUsers = true; rvUsers.set(app.dispatch(token, ui::req("admin.listUsers"))); }
        ImGui::TextUnformatted("检索"); ImGui::SameLine(70); ImGui::SetNextItemWidth(200);
        ImGui::InputTextWithHint("##kw", "学号/工号或姓名", kw.data, sizeof(kw.data));
        ImGui::SameLine(); ImGui::SetNextItemWidth(110);
        const char* lvlLabel = levelFilter == 0 ? "全部角色" : (levelFilter == 1 ? "学生" : (levelFilter == 2 ? "教师" : "管理员"));
        if (ImGui::BeginCombo("##lvl", lvlLabel)) {
            if (ImGui::Selectable("全部角色", levelFilter == 0)) levelFilter = 0;
            if (ImGui::Selectable("学生", levelFilter == 1)) levelFilter = 1;
            if (ImGui::Selectable("教师", levelFilter == 2)) levelFilter = 2;
            if (ImGui::Selectable("管理员", levelFilter == 3)) levelFilter = 3;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("查询")) {
            sm::Request r = ui::req("admin.listUsers");
            if (!kw.empty()) r.params["keyword"] = kw.str();
            if (levelFilter) r.params["level"] = std::to_string(levelFilter);
            rvUsers.set(app.dispatch(token, r));
        }
        ImGui::SameLine();
        if (ImGui::Button("新建账号")) createOpen = true;

        // 左=列表（整高、可滚动），右=操作区（始终可见，不随行数增减被挤出屏幕）
        static ui::Buf tid;
        float opsW = ImGui::GetContentRegionAvail().x * 0.30f;
        if (opsW < 260.0f) opsW = 260.0f;
        ImGui::BeginChild("##usersMain", ImVec2(-opsW - 8.0f, 0), false);
        rvUsers.render("users_tbl", 1e6f);
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("##usersOps", ImVec2(0, 0), true);
        ui::sectionLabel("对账号操作");
        ImGui::TextDisabled("输入学号后选择操作");
        ui::formInput("目标学号", tid);
        ImGui::Spacing();
        if (ImGui::Button("重置密码", ImVec2(-1, 0))) {
            if (tid.empty()) toast.push("请先输入学号", true);
            else {
                sm::Request r = ui::req("admin.resetPassword");
                r.params["count"] = "1"; r.params["r0.id"] = tid.str();
                askConfirm("将把 " + tid.str() + " 的密码重置为 123456，确定？", r);
            }
        }
        if (ImGui::Button("停用", ImVec2(-1, 0))) {
            if (tid.empty()) toast.push("请先输入学号", true);
            else {
                sm::Request r = ui::req("admin.setEnabled");
                r.params["count"] = "1"; r.params["r0.id"] = tid.str(); r.params["r0.enabled"] = "0";
                askConfirm("停用后 " + tid.str() + " 将无法登录，确定？", r);
            }
        }
        if (ImGui::Button("启用", ImVec2(-1, 0))) {
            if (tid.empty()) { toast.push("请先输入学号", true); }
            else {
                sm::Request r = ui::req("admin.setEnabled");
                r.params["count"] = "1"; r.params["r0.id"] = tid.str(); r.params["r0.enabled"] = "1";
                sm::Result res = app.dispatch(token, r);
                toast.fromResult(res);
                if (res.ok) rvUsers.set(app.dispatch(token, ui::req("admin.listUsers")));
            }
        }
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.18f, 0.18f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.70f, 0.24f, 0.24f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.12f, 0.12f, 1));
        bool delClicked = ImGui::Button("删除账号", ImVec2(-1, 0));
        ImGui::PopStyleColor(3);
        if (delClicked) {
            if (tid.empty()) toast.push("请先输入学号", true);
            else {
                sm::Request r = ui::req("admin.deleteUsers");
                r.params["count"] = "1"; r.params["r0.id"] = tid.str();
                askConfirm("将删除 " + tid.str() + " 及其全部数据（含成绩），不可撤销，确定？", r);
            }
        }
        ImGui::EndChild();
    }

    void createModal() {
        if (createOpen) { ImGui::OpenPopup("新建账号"); createOpen = false; }
        if (!ImGui::BeginPopupModal("新建账号", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Dummy(ImVec2(ImGui::GetFontSize() * 17.0f, 0));  // 撑开宽度（随 DPI），避免输入框被挤没
        ui::formCombo("角色", &cRole, {"学生", "教师"});
        ui::formInput("学号/工号", cId, "如 S006 / T004");
        ui::formInput("姓名", cName);
        ui::formCombo("性别", &cGender, {"男", "女"});
        ui::formInput("手机号", cPhone, "11 位数字");
        if (cRole == 0) {
            ui::formInput("年级", cGrade, "如 2023");
            ui::formInput("班级", cClass, "如 1");
        } else {
            ui::formInput("所带班级", cClasses, "格式 2023:1;2023:2");
        }
        ui::formInput("初始密码", cPwd, "留空则使用 123456");
        ImGui::Spacing();
        if (ImGui::Button("创建")) {
            sm::Request r = ui::req("admin.createUsers");
            r.params["count"] = "1";
            r.params["r0.id"] = cId.str();
            r.params["r0.name"] = cName.str();
            r.params["r0.gender"] = (cGender == 0) ? "男" : "女";
            r.params["r0.phone"] = cPhone.str();
            r.params["r0.level"] = (cRole == 0) ? "1" : "2";
            if (cRole == 0) { r.params["r0.grade"] = cGrade.str(); r.params["r0.class"] = cClass.str(); }
            else r.params["r0.classes"] = cClasses.str();
            if (!cPwd.empty()) r.params["r0.password"] = cPwd.str();
            sm::Result res = app.dispatch(token, r);
            if (res.ok) {
                std::string pwd = cPwd.empty() ? "123456" : cPwd.str();
                toast.push("已创建 " + cId.str() + "，初始密码 " + pwd + "，请提醒其登录后修改", false);
                cId.set(""); cName.set(""); cPhone.set(""); cGrade.set(""); cClass.set(""); cClasses.set(""); cPwd.set("");
                rvUsers.set(app.dispatch(token, ui::req("admin.listUsers")));
                ImGui::CloseCurrentPopup();
            } else {
                toast.push(res.msg, true);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("取消")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // ---------------- 成绩 ----------------
    void tabScores() {
        ui::pageHeader("成绩管理", "可修改任意学生的任意科目成绩（受科目区间约束）");
        static ui::Buf id, subj, val;
        static ui::ResultView rv;
        ui::formInput("学号", id, "如 S001");
        ui::formInput("科目", subj, "如 语文");
        ui::formInput("分数", val, "0-100");
        if (ImGui::Button("录入/修改")) {
            sm::Request r = ui::req("admin.setScore");
            r.params["id"] = id.str(); r.params["subject"] = subj.str(); r.params["value"] = val.str();
            sm::Result res = app.dispatch(token, r); toast.fromResult(res); rv.set(res);
        }
        ImGui::SameLine();
        if (ui::dangerButton("删除该科")) {
            sm::Request r = ui::req("admin.delScore");
            r.params["id"] = id.str(); r.params["subject"] = subj.str();
            askConfirm("删除 " + id.str() + " 的 " + subj.str() + " 成绩？", r);
        }
        rv.render("admin_score_tbl", 360.0f);
    }

    // ---------------- 科目 ----------------
    void tabSubjects() {
        ui::pageHeader("科目配置", "删除科目会连带删除所有该科成绩；改上下限会把超限分数钳到边界");
        if (!loadedSubjects) { loadedSubjects = true; rvSubjects.set(app.dispatch(token, ui::req("admin.subject.list"))); }
        if (ImGui::Button("刷新")) rvSubjects.set(app.dispatch(token, ui::req("admin.subject.list")));
        rvSubjects.render("subj_tbl", 220.0f);

        static ui::Buf name, mn, mx, cr;
        ui::sectionLabel("新增 / 修改科目");
        ui::formInput("科目名", name, "如 物理");
        ui::formInput("最低分", mn, "如 0");
        ui::formInput("最高分", mx, "如 100");
        ui::formInput("学分", cr, "如 3");
        auto subjReq = [&](const char* action) {
            sm::Request r = ui::req(action);
            r.params["name"] = name.str();
            if (!mn.empty()) r.params["min"] = mn.str();
            if (!mx.empty()) r.params["max"] = mx.str();
            if (!cr.empty()) r.params["credit"] = cr.str();
            return r;
        };
        if (ImGui::Button("新增科目")) {
            sm::Result res = app.dispatch(token, subjReq("admin.subject.add"));
            toast.fromResult(res);
            if (res.ok) rvSubjects.set(app.dispatch(token, ui::req("admin.subject.list")));
        }
        ImGui::SameLine();
        if (ImGui::Button("修改科目")) {
            sm::Result res = app.dispatch(token, subjReq("admin.subject.edit"));
            toast.fromResult(res);
            if (res.ok) rvSubjects.set(app.dispatch(token, ui::req("admin.subject.list")));
        }
        ImGui::SameLine();
        if (ui::dangerButton("删除科目")) {
            sm::Request r = ui::req("admin.subject.del");
            r.params["name"] = name.str();
            askConfirm("删除科目 " + name.str() + " 会删除全部学生的该科成绩，确定？", r);
        }
    }

    // ---------------- 日志 ----------------
    void tabLogs() {
        ui::pageHeader("操作日志", "登录、增删改、导出等操作均有记录（最新在上）");
        static ui::Buf kw;
        if (!loadedLogs) { loadedLogs = true; rvLogs.set(app.dispatch(token, ui::req("admin.logs.query"))); }
        ImGui::TextUnformatted("关键词"); ImGui::SameLine(70); ImGui::SetNextItemWidth(220);
        ImGui::InputTextWithHint("##kw", "动作或详情", kw.data, sizeof(kw.data));
        ImGui::SameLine();
        if (ImGui::Button("查询")) {
            sm::Request r = ui::req("admin.logs.query");
            if (!kw.empty()) r.params["keyword"] = kw.str();
            rvLogs.set(app.dispatch(token, r));
        }
        ImGui::SameLine();
        if (ImGui::Button("导出")) {
            sm::Result res = app.dispatch(token, ui::req("admin.logs.export"));
            if (res.ok && res.data.size() > 1 && !res.data[1].empty()) {
                std::string path = res.data[1][0]; toast.push("已导出：" + path, false); ImGui::SetClipboardText(path.c_str());
            } else toast.fromResult(res);
        }
        ImGui::SameLine();
        if (ui::dangerButton("清空日志")) askConfirm("将清空全部日志（清空动作本身仍会记录），确定？", ui::req("admin.logs.clear"));
        // 日志最新在上：逆序渲染
        sm::Table rev;
        const auto& t = rvLogs.last.data;
        if (t.size() > 1) { rev.push_back(t[0]); for (size_t i = t.size(); i-- > 1;) rev.push_back(t[i]); }
        else rev = t;
        ui::renderTable(rev, "logs_tbl", 420.0f);
    }

    // ---------------- 备份 ----------------
    void tabBackup() {
        ui::pageHeader("备份恢复", "备份位于 backups/，恢复前会自动快照当前数据");
        if (!loadedBackups) { loadedBackups = true; rvBackups.set(app.dispatch(token, ui::req("admin.backupList"))); }
        if (ImGui::Button("立即备份")) {
            sm::Result res = app.dispatch(token, ui::req("admin.backup"));
            toast.fromResult(res);
            rvBackups.set(app.dispatch(token, ui::req("admin.backupList")));
        }
        ImGui::SameLine();
        if (ImGui::Button("刷新列表")) rvBackups.set(app.dispatch(token, ui::req("admin.backupList")));

        static int selBackup = -1;
        const auto& t = rvBackups.last.data;
        if (t.size() <= 1) {
            ImGui::TextDisabled("暂无备份，点击「立即备份」创建第一份");
            return;
        }
        if (ImGui::BeginTable("bk_tbl", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 240))) {
            ImGui::TableSetupColumn("时间");
            ImGui::TableSetupColumn("路径");
            ImGui::TableHeadersRow();
            for (size_t r = 1; r < t.size(); ++r) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                bool sel = (selBackup == static_cast<int>(r));
                if (ImGui::Selectable(t[r][0].c_str(), sel, ImGuiSelectableFlags_SpanAllColumns)) selBackup = static_cast<int>(r);
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(t[r].size() > 1 ? t[r][1].c_str() : "");
            }
            ImGui::EndTable();
        }
        if (selBackup > 0 && selBackup < static_cast<int>(t.size())) {
            std::string path = t[selBackup].size() > 1 ? t[selBackup][1] : "";
            ImGui::Text("已选择：%s", path.c_str());
            if (ui::dangerButton("恢复此备份")) {
                sm::Request r = ui::req("admin.restore");
                r.params["path"] = path;
                askConfirm("恢复 " + t[selBackup][0] + " 将覆盖当前全部数据，确定？", r);
            }
        }
    }
};

}  // namespace ui
