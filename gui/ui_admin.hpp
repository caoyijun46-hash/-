// ui_admin.hpp — 管理员视图：账号（列表+新建弹窗）、成绩、科目、日志、备份恢复。
#pragma once

#include <set>
#include <string>
#include <vector>

#include "ui_common.hpp"
#include "../core/app.hpp"

namespace ui {

struct AdminPage {
    sm::App& app;
    std::string token;
    ui::Toast& toast;

    ui::ResultView rvSubjects, rvLogs, rvBackups, rvRoster;
    bool loadedSubjects = false, loadedLogs = false, loadedBackups = false, loadedRoster = false;

    // 全量数据总表：选中的学号 + 多选集合（批量账号操作用）
    std::string selRosterId;
    std::set<std::string> rosterChecked;
    ui::Buf rGrade, rClass;        // 详情里改年级/班级
    ui::Buf rName, rPhone;         // 详情里改姓名/手机
    int rGender = 0;               // 详情里改性别
    ui::Buf addClass;              // 教师添加班级

    bool confirmOpen = false;
    std::string confirmText;
    sm::Request pendingReq;

    bool createOpen = false;
    ui::Buf cId, cName, cPhone, cGrade, cClass, cClasses, cPwd;
    int cRole = 0;
    int cGender = 0;
    int cMode = 0;                 // 0=单个 1=批量粘贴
    ui::Buf cBatch;
    std::string cBatchErr;

    AdminPage(sm::App& a, std::string t, ui::Toast& tt) : app(a), token(std::move(t)), toast(tt) {}

    void render() {
        if (ImGui::BeginTabBar("admin_tabs")) {
            if (ImGui::BeginTabItem("人员数据", nullptr, ui::debugTabFlag(0))) { tabRoster(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("科目", nullptr, ui::debugTabFlag(1))) { tabSubjects(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("日志", nullptr, ui::debugTabFlag(2))) { tabLogs(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("备份恢复", nullptr, ui::debugTabFlag(3))) { tabBackup(); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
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
        else if (action.rfind("admin.deleteUsers", 0) == 0 || action.rfind("admin.setEnabled", 0) == 0 ||
                 action.rfind("admin.resetPassword", 0) == 0 || action.rfind("admin.setScore", 0) == 0 ||
                 action.rfind("admin.delScore", 0) == 0 || action.rfind("admin.editPerson", 0) == 0)
            rvRoster.set(app.dispatch(token, ui::req("admin.roster")));
        else if (action.rfind("admin.backup", 0) == 0) rvBackups.set(app.dispatch(token, ui::req("admin.backupList")));
        else if (action == "admin.logs.clear") rvLogs.set(app.dispatch(token, ui::req("admin.logs.query")));    }

    void createModal() {
        if (createOpen) { ImGui::OpenPopup("新建账号"); createOpen = false; }
        if (!ImGui::BeginPopupModal("新建账号", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Dummy(ImVec2(ImGui::GetFontSize() * 22.0f, 0));  // 撑开宽度（随 DPI）

        // 模式选择：单个 / 批量粘贴
        if (ImGui::RadioButton("单个", cMode == 0)) cMode = 0;
        ImGui::SameLine();
        if (ImGui::RadioButton("批量粘贴", cMode == 1)) cMode = 1;
        ImGui::Separator();

        if (cMode == 0) {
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
        } else {
            ImGui::TextUnformatted("学生：学号|姓名|性别|手机号|年级|班级    教师：工号|姓名|性别|手机号|所带班级");
            ImGui::InputTextMultiline("##batch", cBatch.data, sizeof(cBatch.data), ImVec2(ImGui::GetFontSize() * 34.0f, ImGui::GetFontSize() * 10.0f),
                                      0, nullptr, nullptr);
            if (!cBatchErr.empty()) ImGui::TextColored(ImVec4(1, 0.45f, 0.45f, 1), "%s", cBatchErr.c_str());
        }
        ImGui::Spacing();

        if (ImGui::Button("创建")) {
            if (cMode == 0) {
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
                    toast.push("已创建 " + cId.str() + "，初始密码 " + pwd, false);
                    cId.set(""); cName.set(""); cPhone.set(""); cGrade.set(""); cClass.set(""); cClasses.set(""); cPwd.set("");
                    rvRoster.set(app.dispatch(token, ui::req("admin.roster")));
                    ImGui::CloseCurrentPopup();
                } else toast.push(res.msg, true);
            } else {
                submitBatch();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("取消")) { cBatchErr.clear(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }

    // 批量粘贴：解析多行 -> r{i}.* -> 一次性 admin.createUsers（后端原子）
    void submitBatch() {
        cBatchErr.clear();
        std::string text = cBatch.str();
        std::vector<std::string> lines;
        {
            std::string cur;
            for (char ch : text) {
                if (ch == '\r') continue;
                if (ch == '\n') { lines.push_back(cur); cur.clear(); }
                else cur.push_back(ch);
            }
            if (!cur.empty()) lines.push_back(cur);
        }
        std::vector<std::vector<std::string>> rows;
        int ln = 0;
        for (auto& line : lines) {
            ++ln;
            std::string t = line;
            // 去首尾空白
            size_t b = t.find_first_not_of(" \t");
            if (b == std::string::npos) continue;  // 空行跳过
            t = t.substr(b);
            size_t e = t.find_last_not_of(" \t");
            if (e != std::string::npos) t = t.substr(0, e + 1);
            std::vector<std::string> f;
            std::string cur;
            for (char ch : t) { if (ch == '|') { f.push_back(cur); cur.clear(); } else cur.push_back(ch); }
            f.push_back(cur);
            for (auto& x : f) { size_t p = x.find_first_not_of(" \t"); x = (p == std::string::npos) ? "" : x.substr(p); }
            while (!f.empty() && f.back().empty()) f.pop_back();
            if (f.empty()) continue;
            bool isTeacher = f[0].size() && (f[0][0] == 'T' || f[0][0] == 't');
            size_t need = isTeacher ? 5 : 6;
            if (f.size() != need) {
                cBatchErr = "第 " + std::to_string(ln) + " 行字段数应为 " + std::to_string(need) + "（实际 " + std::to_string(f.size()) + "）";
                return;
            }
            rows.push_back(f);
        }
        if (rows.empty()) { cBatchErr = "没有可解析的账号行"; return; }

        sm::Request r = ui::req("admin.createUsers");
        r.params["count"] = std::to_string(rows.size());
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& f = rows[i];
            std::string p = "r" + std::to_string(i) + ".";
            bool isTeacher = f[0].size() && (f[0][0] == 'T' || f[0][0] == 't');
            r.params[p + "id"] = f[0];
            r.params[p + "name"] = f[1];
            r.params[p + "gender"] = f[2];
            r.params[p + "phone"] = f[3];
            if (isTeacher) { r.params[p + "level"] = "2"; r.params[p + "classes"] = f[4]; }
            else { r.params[p + "level"] = "1"; r.params[p + "grade"] = f[4]; r.params[p + "class"] = f[5]; }
        }
        sm::Result res = app.dispatch(token, r);
        if (res.ok) {
            toast.push("已批量创建 " + std::to_string(rows.size()) + " 个账号（初始密码 123456）", false);
            cBatch.set("");
            rvRoster.set(app.dispatch(token, ui::req("admin.roster")));
            ImGui::CloseCurrentPopup();
        } else {
            // 后端返回逐行错误表：把详情拼到弹窗内提示
            cBatchErr = res.msg;
            if (!res.data.empty()) {
                cBatchErr += "：";
                for (size_t i = 1; i < res.data.size() && i <= 8; ++i)
                    if (!res.data[i].empty()) cBatchErr += "\n" + res.data[i][0];
            }
            toast.push("批量创建失败，见弹窗提示", true);
        }
    }

    // ---------------- 数据（全量总表） ----------------
    static const char* roleCn(const std::string& v) {
        if (v == "1") return "学生";
        if (v == "2") return "教师";
        if (v == "3") return "管理员";
        return "-";
    }
    static int colOf(const sm::Table& t, const std::string& key) {
        if (t.empty()) return -1;
        for (size_t c = 0; c < t[0].size(); ++c)
            if (t[0][c] == key) return static_cast<int>(c);
        return -1;
    }
    static std::string cellOf(const sm::Table& t, int row, const std::string& key) {
        int c = colOf(t, key);
        if (c < 0 || row < 0 || row >= static_cast<int>(t.size())) return "";
        if (c >= static_cast<int>(t[row].size())) return "";
        return t[row][c];
    }

    void tabRoster() {
        if (!loadedRoster) { loadedRoster = true; rvRoster.set(app.dispatch(token, ui::req("admin.roster"))); }
        if (ImGui::Button("刷新")) rvRoster.set(app.dispatch(token, ui::req("admin.roster")));
        ImGui::SameLine();
        if (ImGui::Button("新建账号")) createOpen = true;
        ImGui::SameLine();
        ImGui::Text("已勾选 %d 人", static_cast<int>(rosterChecked.size()));
        ImGui::SameLine();
        {
            const auto& tt = rvRoster.last.data;
            // 全选只针对非管理员（管理员不可批量删除/停用）
            bool all = true, any = false;
            for (size_t r = 1; r < tt.size(); ++r) {
                if (cellOf(tt, static_cast<int>(r), "level") == "3") continue;
                any = true;
                if (!rosterChecked.count(cellOf(tt, static_cast<int>(r), "id"))) { all = false; break; }
            }
            if (!any) all = false;
            if (ImGui::Button(all ? "全不选" : "全选")) {
                if (all) rosterChecked.clear();
                else for (size_t r = 1; r < tt.size(); ++r) {
                    if (cellOf(tt, static_cast<int>(r), "level") == "3") continue;
                    rosterChecked.insert(cellOf(tt, static_cast<int>(r), "id"));
                }
            }
        }

        const auto& t = rvRoster.last.data;
        float rightW = ImGui::GetContentRegionAvail().x * 0.34f;
        if (rightW < 340.0f) rightW = 340.0f;

        // 左：全量总表（行首复选框；点其他列选中看详情）
        ImGui::BeginChild("##rosterTbl", ImVec2(-rightW - 8.0f, 0), false);
        if (t.size() <= 1) {
            ImGui::TextUnformatted("暂无数据");
        } else if (ImGui::BeginTable("roster", 11,
                                     ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                         ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit,
                                     ImVec2(0, ImGui::GetContentRegionAvail().y))) {
            const char* hdr[] = {"选", "学号", "角色", "状态", "姓名", "年级", "班级", "所带班级", "总分", "平均", "绩点"};
            for (int c = 0; c < 11; ++c) {
                ImGuiTableColumnFlags cf = (c == 0) ? ImGuiTableColumnFlags_WidthFixed : 0;
                float w = (c == 0) ? (ImGui::GetFrameHeight() + 14.0f) : 0.0f;
                ImGui::TableSetupColumn(hdr[c], cf, w);
            }
            ImGui::TableHeadersRow();
            // 勾选列表头：整列全选/全不选（不含管理员）
            ImGui::TableSetColumnIndex(0);
            {
                bool all = true, any = false;
                for (size_t rr = 1; rr < t.size(); ++rr) {
                    if (cellOf(t, static_cast<int>(rr), "level") == "3") continue;
                    any = true;
                    if (!rosterChecked.count(cellOf(t, static_cast<int>(rr), "id"))) { all = false; break; }
                }
                if (!any) all = false;
                if (ImGui::Checkbox("##all", &all)) {
                    if (all) for (size_t rr = 1; rr < t.size(); ++rr) {
                        if (cellOf(t, static_cast<int>(rr), "level") == "3") continue;
                        rosterChecked.insert(cellOf(t, static_cast<int>(rr), "id"));
                    }
                    else rosterChecked.clear();
                }
            }
            for (size_t r = 1; r < t.size(); ++r) {
                std::string id = cellOf(t, static_cast<int>(r), "id");
                std::string role = cellOf(t, static_cast<int>(r), "level");
                std::string enabled = cellOf(t, static_cast<int>(r), "enabled");
                ImGui::TableNextRow();
                if (id == selRosterId)
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(50, 90, 140, 130));
                ImGui::TableSetColumnIndex(0);
                if (role != "3") {  // 管理员不可勾选
                    bool checked = rosterChecked.count(id) > 0;
                    ImGui::PushID(id.c_str());
                    if (ImGui::Checkbox("##c", &checked)) { if (checked) rosterChecked.insert(id); else rosterChecked.erase(id); }
                    ImGui::PopID();
                }
                ImGui::TableSetColumnIndex(1);
                if (ImGui::Selectable(id.c_str(), id == selRosterId)) selectRosterRow(id);
                ImGui::TableSetColumnIndex(2); ImGui::TextUnformatted(roleCn(role));
                ImGui::TableSetColumnIndex(3);
                if (role == "3") ImGui::TextUnformatted("-");
                else if (enabled == "0") ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.45f, 1), "停用");
                else ImGui::TextUnformatted("启用");
                ImGui::TableSetColumnIndex(4); ImGui::TextUnformatted(cellOf(t, static_cast<int>(r), "name").c_str());
                ImGui::TableSetColumnIndex(5); ImGui::TextUnformatted(cellOf(t, static_cast<int>(r), "grade").c_str());
                ImGui::TableSetColumnIndex(6); ImGui::TextUnformatted(cellOf(t, static_cast<int>(r), "class").c_str());
                ImGui::TableSetColumnIndex(7); ImGui::TextUnformatted(cellOf(t, static_cast<int>(r), "classes").c_str());
                ImGui::TableSetColumnIndex(8); ImGui::TextUnformatted(cellOf(t, static_cast<int>(r), "总分").c_str());
                ImGui::TableSetColumnIndex(9); ImGui::TextUnformatted(cellOf(t, static_cast<int>(r), "平均").c_str());
                ImGui::TableSetColumnIndex(10); ImGui::TextUnformatted(cellOf(t, static_cast<int>(r), "绩点").c_str());
            }
            ImGui::EndTable();
        }
        ImGui::EndChild();

        // 右：详情 / 批量
        ImGui::SameLine();
        ImGui::BeginChild("##rosterDetail", ImVec2(0, 0), true);
        if (!selRosterId.empty()) {
            rosterDetail();
        } else {
            rosterBatch();
        }
        ImGui::EndChild();
    }

    void selectRosterRow(const std::string& id) {
        selRosterId = id;
        addClass.set("");
        const auto& t = rvRoster.last.data;
        int row = -1;
        for (size_t r = 1; r < t.size(); ++r) if (cellOf(t, static_cast<int>(r), "id") == id) { row = static_cast<int>(r); break; }
        if (row < 0) return;
        rName.set(cellOf(t, row, "name") == "-" ? "" : cellOf(t, row, "name"));
        rPhone.set(cellOf(t, row, "phone") == "-" ? "" : cellOf(t, row, "phone"));
        rGender = (cellOf(t, row, "gender") == "女") ? 1 : 0;
        rGrade.set(cellOf(t, row, "grade") == "-" ? "" : cellOf(t, row, "grade"));
        rClass.set(cellOf(t, row, "class") == "-" ? "" : cellOf(t, row, "class"));
    }

    void rosterDetail() {
        const auto& t = rvRoster.last.data;
        int row = -1;
        for (size_t r = 1; r < t.size(); ++r) if (cellOf(t, static_cast<int>(r), "id") == selRosterId) { row = static_cast<int>(r); break; }
        if (row < 0) { ImGui::TextUnformatted("（该行已不存在，请刷新）"); return; }
        std::string role = cellOf(t, row, "level");
        ImGui::Text("%s  %s", selRosterId.c_str(), roleCn(role));
        ImGui::Separator();

        if (role == "3") {
            ImGui::TextUnformatted("管理员账号无个人信息");
            ImGui::Spacing();
            if (ImGui::Button("← 返回")) selRosterId.clear();
            return;
        }

        // 公共资料：姓名/性别/手机
        ui::formInput("姓名", rName, "");
        ui::formCombo("性别", &rGender, {"男", "女"});
        ui::formInput("手机号", rPhone, "11 位数字");
        ImGui::Spacing();
        if (ImGui::Button("保存资料")) { saveRosterPerson(); }

        ImGui::Separator();
        if (role == "1") {
            // 学生：年级/班级 + 各科成绩（可增/删科目）
            ui::formInput("年级", rGrade, "如 2023");
            ui::formInput("班级", rClass, "如 1");
            if (ImGui::Button("保存班级")) {
                if (rGrade.empty() || rClass.empty()) toast.push("年级与班级需同时填写", true);
                else {
                    sm::Request r = ui::req("admin.editPerson");
                    r.params["id"] = selRosterId; r.params["grade"] = rGrade.str(); r.params["class"] = rClass.str();
                    sm::Result res = app.dispatch(token, r); toast.fromResult(res);
                    if (res.ok) rvRoster.set(app.dispatch(token, ui::req("admin.roster")));
                }
            }
            ImGui::Separator();
            rosterScores();
        } else if (role == "2") {
            // 教师：所带班级可增删
            teacherClasses();
        }

        ImGui::Separator();
        accountOps();
        ImGui::Spacing();
        if (ImGui::Button("← 返回")) { selRosterId.clear(); }
    }

    // 保存姓名/性别/手机（学生或教师）
    void saveRosterPerson() {
        sm::Request r = ui::req("admin.editPerson");
        r.params["id"] = selRosterId;
        if (!rName.empty()) r.params["name"] = rName.str();
        r.params["gender"] = (rGender == 0) ? "男" : "女";
        if (!rPhone.empty()) r.params["phone"] = rPhone.str();
        sm::Result res = app.dispatch(token, r);
        toast.fromResult(res);
        if (res.ok) rvRoster.set(app.dispatch(token, ui::req("admin.roster")));
    }

    // 教师所带班级：逐条显示，可删除；“添加班级”输入 年级:班级
    void teacherClasses() {
        const auto& t = rvRoster.last.data;
        int row = -1;
        for (size_t r = 1; r < t.size(); ++r) if (cellOf(t, static_cast<int>(r), "id") == selRosterId) { row = static_cast<int>(r); break; }
        std::string spec = row >= 0 ? cellOf(t, row, "classes") : "";
        // 解析成列表
        std::vector<std::string> cls;
        { std::string cur; for (char ch : spec) { if (ch == ';') { if (!cur.empty()) cls.push_back(cur); cur.clear(); } else cur.push_back(ch); } if (!cur.empty()) cls.push_back(cur); }
        ImGui::TextUnformatted("所带班级");
        int removeIdx = -1;
        for (int i = 0; i < static_cast<int>(cls.size()); ++i) {
            ImGui::PushID(i);
            ImGui::TextUnformatted(cls[i].c_str());
            ImGui::SameLine();
            if (ui::dangerButton("移除")) removeIdx = i;
            ImGui::PopID();
        }
        if (removeIdx >= 0) {
            std::vector<std::string> next;
            for (int i = 0; i < static_cast<int>(cls.size()); ++i) if (i != removeIdx) next.push_back(cls[i]);
            commitTeacherClasses(next);
        }
        ui::formInput("添加班级", addClass, "如 2024:2");
        if (ImGui::Button("添加") && !addClass.empty()) {
            bool dup = false;
            for (auto& c : cls) if (c == addClass.str()) dup = true;
            if (dup) toast.push("该班级已存在", true);
            else { cls.push_back(addClass.str()); commitTeacherClasses(cls); addClass.set(""); }
        }
    }

    void commitTeacherClasses(const std::vector<std::string>& cls) {
        std::string spec;
        for (size_t i = 0; i < cls.size(); ++i) { if (i) spec += ";"; spec += cls[i]; }
        sm::Request r = ui::req("admin.editPerson");
        r.params["id"] = selRosterId;
        r.params["classes"] = spec;  // 空串表示清空，后端 editPerson 会 clear 再 parse
        sm::Result res = app.dispatch(token, r);
        toast.fromResult(res);
        if (res.ok) rvRoster.set(app.dispatch(token, ui::req("admin.roster")));
    }

    // 账号操作：重置密码/停用/启用/删除（当前选中的人）
    void accountOps() {
        const auto& t = rvRoster.last.data;
        int row = -1;
        for (size_t r = 1; r < t.size(); ++r) if (cellOf(t, static_cast<int>(r), "id") == selRosterId) { row = static_cast<int>(r); break; }
        std::string role = row >= 0 ? cellOf(t, row, "level") : "";
        if (role == "3") return;  // 管理员不可操作
        ImGui::TextUnformatted("账号操作");
        if (ImGui::Button("重置密码")) {
            sm::Request r = ui::req("admin.resetPassword");
            r.params["count"] = "1"; r.params["r0.id"] = selRosterId;
            askConfirm("将把 " + selRosterId + " 的密码重置为 123456，确定？", r);
        }
        ImGui::SameLine();
        if (ImGui::Button("停用")) {
            sm::Request r = ui::req("admin.setEnabled");
            r.params["count"] = "1"; r.params["r0.id"] = selRosterId; r.params["r0.enabled"] = "0";
            askConfirm("停用后 " + selRosterId + " 将无法登录，确定？", r);
        }
        ImGui::SameLine();
        if (ImGui::Button("启用")) {
            sm::Request r = ui::req("admin.setEnabled");
            r.params["count"] = "1"; r.params["r0.id"] = selRosterId; r.params["r0.enabled"] = "1";
            sm::Result res = app.dispatch(token, r); toast.fromResult(res);
            if (res.ok) rvRoster.set(app.dispatch(token, ui::req("admin.roster")));
        }
        ImGui::SameLine();
        if (ui::dangerButton("删除账号")) {
            sm::Request r = ui::req("admin.deleteUsers");
            r.params["count"] = "1"; r.params["r0.id"] = selRosterId;
            askConfirm("将删除 " + selRosterId + " 及其全部数据（含成绩），不可撤销，确定？", r);
        }
    }

    void rosterScores() {
        // 取该生成绩，逐科 InputFloat；仅提交“已录入且被改动”的科目，避免把未录科目写成 0。
        sm::Request r = ui::req("admin.studentScores"); r.params["id"] = selRosterId;
        sm::Result sc = app.dispatch(token, r);
        if (!sc.ok) { ImGui::TextUnformatted("无法读取成绩"); return; }
        struct EditRow { std::string subj; float orig; float cur; bool recorded; };
        static std::vector<EditRow> edits;
        static std::string editFor;
        if (editFor != selRosterId) {
            edits.clear(); editFor = selRosterId;
            for (size_t i = 1; i < sc.data.size(); ++i) {
                if (sc.data[i].empty()) continue;
                const std::string& k = sc.data[i][0];
                if (k == "总分" || k == "平均") break;
                bool has = sc.data[i].size() > 1 && sc.data[i][1] != "-";
                float v = 0.f;
                if (has) try { v = std::stof(sc.data[i][1]); } catch (...) { has = false; }
                edits.push_back({k, v, v, has});
            }
        }
        ImGui::TextUnformatted("各科成绩");
        std::vector<int> missing;  // 未录科目的下标
        int delIdx = -1;
        for (int i = 0; i < static_cast<int>(edits.size()); ++i) {
            auto& e = edits[i];
            ImGui::PushID(e.subj.c_str());
            if (!e.recorded) {
                ImGui::BeginDisabled();
                float dummy = 0.f;
                ImGui::SetNextItemWidth(90);
                ImGui::InputFloat("##v", &dummy, 0, 0, "未录入");
                ImGui::EndDisabled();
                missing.push_back(i);
            } else {
                ImGui::SetNextItemWidth(90);
                ImGui::InputFloat("##v", &e.cur, 0, 0, "%.0f");
            }
            ImGui::SameLine(); ImGui::TextUnformatted(e.subj.c_str());
            if (e.recorded) {
                ImGui::SameLine();
                if (ui::dangerButton("删除该科")) delIdx = i;
            }
            ImGui::PopID();
        }
        if (delIdx >= 0) {
            sm::Request d = ui::req("admin.delScore");
            d.params["id"] = selRosterId; d.params["subject"] = edits[delIdx].subj;
            sm::Result res = app.dispatch(token, d); toast.fromResult(res);
            if (res.ok) { rvRoster.set(app.dispatch(token, ui::req("admin.roster"))); editFor.clear(); }
        }
        if (ImGui::Button("保存成绩")) {
            sm::Request w = ui::req("admin.setScoreSheet"); w.params["id"] = selRosterId;
            int n = 0;
            for (auto& e : edits)
                if (e.recorded && e.cur != e.orig) { w.params[e.subj] = std::to_string(static_cast<int>(e.cur)); ++n; }
            if (n == 0) { toast.push("没有改动", true); return; }
            sm::Result res = app.dispatch(token, w); toast.fromResult(res);
            if (res.ok) { rvRoster.set(app.dispatch(token, ui::req("admin.roster"))); editFor.clear(); }
        }
        // 新增科目成绩（给未录入的科目补录）：下拉选未录科目 + 分数
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120);
        static ui::Buf newSubj, newVal;
        static std::string subjFor;
        if (subjFor != selRosterId) { subjFor = selRosterId; newSubj.set(""); newVal.set(""); }
        if (ImGui::BeginCombo("##addSubj", newSubj.empty() ? "补录科目" : newSubj.str().c_str())) {
            for (int i : missing) {
                const std::string& name = edits[i].subj;
                if (ImGui::Selectable(name.c_str())) newSubj.set(name);
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine(); ImGui::SetNextItemWidth(80);
        ImGui::InputTextWithHint("##addVal", "分数", newVal.data, sizeof(newVal.data));
        ImGui::SameLine();
        if (ImGui::Button("补录") && !newSubj.empty() && !newVal.empty()) {
            sm::Request w = ui::req("admin.setScore");
            w.params["id"] = selRosterId; w.params["subject"] = newSubj.str(); w.params["value"] = newVal.str();
            sm::Result res = app.dispatch(token, w); toast.fromResult(res);
            if (res.ok) { rvRoster.set(app.dispatch(token, ui::req("admin.roster"))); editFor.clear(); newSubj.set(""); newVal.set(""); }
        }
    }

    // 批量操作：对勾选的账号执行 删除/启用/停用/重置密码
    void rosterBatch() {
        int n = static_cast<int>(rosterChecked.size());
        ImGui::Text("已勾选 %d 人", n);
        bool hasSel = n > 0;
        ImGui::BeginDisabled(!hasSel);
        if (ImGui::Button("启用", ImVec2(-1, 0))) {
            sm::Request r = ui::req("admin.setEnabled");
            int i = 0;
            for (const auto& id : rosterChecked) { std::string p = "r" + std::to_string(i++) + "."; r.params[p + "id"] = id; r.params[p + "enabled"] = "1"; }
            r.params["count"] = std::to_string(i);
            askConfirm("将启用勾选的 " + std::to_string(n) + " 个账号，确定？", r);
        }
        if (ImGui::Button("停用", ImVec2(-1, 0))) {
            sm::Request r = ui::req("admin.setEnabled");
            int i = 0;
            for (const auto& id : rosterChecked) { std::string p = "r" + std::to_string(i++) + "."; r.params[p + "id"] = id; r.params[p + "enabled"] = "0"; }
            r.params["count"] = std::to_string(i);
            askConfirm("停用后勾选的 " + std::to_string(n) + " 个账号将无法登录，确定？", r);
        }
        if (ImGui::Button("重置密码", ImVec2(-1, 0))) {
            sm::Request r = ui::req("admin.resetPassword");
            int i = 0;
            for (const auto& id : rosterChecked) { std::string p = "r" + std::to_string(i++) + ".id"; r.params[p] = id; }
            r.params["count"] = std::to_string(i);
            askConfirm("将把勾选的 " + std::to_string(n) + " 个账号密码重置为 123456，确定？", r);
        }
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.18f, 0.18f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.70f, 0.24f, 0.24f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.12f, 0.12f, 1));
        bool del = ImGui::Button("删除账号", ImVec2(-1, 0));
        ImGui::PopStyleColor(3);
        if (del) {
            sm::Request r = ui::req("admin.deleteUsers");
            int i = 0;
            for (const auto& id : rosterChecked) { std::string p = "r" + std::to_string(i++) + ".id"; r.params[p] = id; }
            r.params["count"] = std::to_string(i);
            askConfirm("将删除勾选的 " + std::to_string(n) + " 个账号及其全部数据（含成绩），不可撤销，确定？", r);
        }
        ImGui::EndDisabled();
    }


    // ---------------- 科目 ----------------
    void tabSubjects() {
        ui::pageHeader("科目配置", "");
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
        static ui::Buf kw;
        static int logLimit = [] { const char* e = std::getenv("SM_LOGLIMIT"); int v = e ? std::atoi(e) : 200; return v > 0 ? v : 200; }();
        auto queryLogs = [&]() {
            sm::Request r = ui::req("admin.logs.query");
            if (!kw.empty()) r.params["keyword"] = kw.str();
            r.params["limit"] = std::to_string(logLimit);
            rvLogs.set(app.dispatch(token, r));
        };
        if (!loadedLogs) { loadedLogs = true; queryLogs(); }
        ImGui::TextUnformatted("关键词"); ImGui::SameLine(70); ImGui::SetNextItemWidth(220);
        ImGui::InputTextWithHint("##kw", "操作名或详情内容", kw.data, sizeof(kw.data));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150);
        if (ImGui::BeginCombo("##limit", ("最近 " + std::to_string(logLimit) + " 条").c_str())) {
            for (int n : {100, 200, 500, 1000, 2000}) {
                std::string label = "最近 " + std::to_string(n) + " 条";
                if (ImGui::Selectable(label.c_str(), logLimit == n)) { logLimit = n; queryLogs(); }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("查询")) queryLogs();
        ImGui::SameLine();
        if (ImGui::Button("操作名")) ImGui::OpenPopup("##actionsPopup");
        if (ImGui::BeginPopup("##actionsPopup")) {
            static const std::pair<const char*, const char*> acts[] = {
                {"登录", "auth.login"}, {"查看登录记录", "session.loginRecords"},
                {"修改密码", "session.changePassword"}, {"查看个人信息", "person.info"},
                {"查看成绩", "score.view"}, {"查看学业统计", "stats.personal"},
                {"查看成绩分布", "stats.distribution"}, {"导出个人成绩", "student.export"},
                {"查看学生列表", "teacher.students"}, {"编辑学生信息", "teacher.editStudent"},
                {"录入/修改成绩", "teacher.setScore"}, {"删除成绩", "teacher.delScore"},
                {"生成排名", "teacher.ranking"}, {"班级统计", "teacher.stats"},
                {"导出班级数据", "teacher.export"}, {"导入成绩", "teacher.import"},
                {"查看账号列表", "admin.listUsers"}, {"创建账号", "admin.createUsers"},
                {"删除账号", "admin.deleteUsers"}, {"启用/停用账号", "admin.setEnabled"},
                {"重置密码", "admin.resetPassword"}, {"编辑人员信息", "admin.editPerson"},
                {"修改成绩", "admin.setScore"}, {"删除成绩", "admin.delScore"},
                {"批量修改成绩", "admin.setScoreSheet"}, {"查看人员数据", "admin.roster"},
                {"批量编辑人员", "admin.batchEditPerson"}, {"新增科目", "admin.subject.add"},
                {"修改科目", "admin.subject.edit"}, {"删除科目", "admin.subject.del"},
                {"查看科目", "admin.subject.list"}, {"查询日志", "admin.logs.query"},
                {"导出日志", "admin.logs.export"}, {"清空日志", "admin.logs.clear"},
                {"备份数据", "admin.backup"}, {"查看备份", "admin.backupList"},
                {"恢复备份", "admin.restore"},
            };
            for (const auto& a : acts)
                if (ImGui::Selectable(a.first)) { kw.set(a.second); queryLogs(); }
            ImGui::EndPopup();
        }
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
            ImGui::TextUnformatted("暂无备份");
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
