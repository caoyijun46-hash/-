// ui_common.hpp — GUI 公共件：中文表头/取值映射、toast 反馈、页头、表格、表单。
#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "imgui.h"
#include "../core/contract.hpp"

namespace ui {

inline sm::Request req(const char* action) {
    sm::Request r;
    r.action = action;
    return r;
}

// ---------------- 中英文映射（仅用于显示，不改后端契约） ----------------
inline std::string labelOf(const std::string& key) {
    static const std::unordered_map<std::string, std::string> m = {
        {"id", "学号"}, {"name", "姓名"}, {"gender", "性别"}, {"phone", "手机号"},
        {"grade", "年级"}, {"class", "班级"}, {"role", "身份"}, {"classes", "所带班级"},
        {"rank", "名次"}, {"科目", "科目"}, {"分数", "分数"}, {"总分", "总分"}, {"平均", "平均"},
        {"绩点", "绩点"}, {"统计项", "统计项"}, {"数值", "数值"}, {"班级排名", "班级名次"},
        {"班级人数", "班级人数"}, {"min", "最低分"}, {"max", "最高分"}, {"credit", "学分"},
        {"level", "角色"}, {"enabled", "状态"}, {"时间", "时间"}, {"账号", "账号"},
        {"操作", "操作"}, {"结果", "结果"}, {"详情", "详情"}, {"路径", "路径"},
        {"文件数", "文件数"}, {"错误", "错误"}, {"学号", "学号"}, {"平均分", "平均分"},
        {"最高分", "最高分"}, {"最低分", "最低分"}, {"及格人数", "及格人数"},
        {"不及格人数", "不及格人数"}, {"及格率", "及格率"}, {"已录人数", "已录人数"},
        {"分数段", "分数段"}, {"人数", "人数"}, {"action", "动作"}, {"desc", "说明"},
        {"params", "参数"}, {"value", "值"}, {"字段", "字段"},
    };
    auto it = m.find(key);
    return it == m.end() ? key : it->second;
}

inline bool allDigits(const std::string& v) {
    if (v.empty()) return false;
    for (char c : v)
        if (c < '0' || c > '9') return false;
    return true;
}

// 动作名 -> 中文（定义在文件末尾）
inline std::string actionCn(const std::string& action);

inline std::string valueOf(const std::string& header, const std::string& value) {
    std::string h = labelOf(header);
    if (h == "状态" && (value == "0" || value == "false")) return "停用";
    if (h == "状态" && (value == "1" || value == "true")) return "启用";
    if (h == "身份" || h == "role") {
        if (value == "student") return "学生";
        if (value == "teacher") return "教师";
        if (value == "admin") return "管理员";
    }
    if (h == "角色" && value == "1") return "学生";
    if (h == "角色" && value == "2") return "教师";
    if (h == "角色" && value == "3") return "管理员";
    if (h == "结果" && value == "OK") return "成功";
    if (h == "结果" && value == "FAIL") return "失败";
    if (h == "年级" && allDigits(value)) return value + "级";
    if (h == "班级" && allDigits(value)) return value + "班";
    if (h == "操作") return actionCn(value);  // 原始动作名 -> 中文
    return value;
}

// ---------------- Toast 反馈 ----------------
struct Toast {
    struct Item {
        std::string text;
        bool error;
        double expireAt;
    };
    std::vector<Item> items;

    void push(const std::string& text, bool error) {
        items.push_back({text, error, ImGui::GetTime() + 4.0});
        if (items.size() > 6) items.erase(items.begin());
    }
    void fromResult(const sm::Result& r, bool silent = false) {
        if (silent) return;
        std::string msg = r.msg;
        if (msg.empty()) msg = r.ok ? "操作成功" : "操作失败";
        push(msg, !r.ok);
    }
    void draw() {
        double now = ImGui::GetTime();
        ImGuiIO& io = ImGui::GetIO();
        for (int i = static_cast<int>(items.size()) - 1; i >= 0; --i)
            if (now > items[i].expireAt) items.erase(items.begin() + i);
        float y = io.DisplaySize.y - 20.0f;
        for (const auto& it : items) {
            ImVec2 ts = ImGui::CalcTextSize(it.text.c_str());
            float w = ts.x + 32.0f, h = ts.y + 20.0f;
            float x = io.DisplaySize.x - w - 20.0f;
            y -= h;
            ImDrawList* dl = ImGui::GetForegroundDrawList();
            ImU32 bg = it.error ? IM_COL32(150, 40, 40, 235) : IM_COL32(40, 120, 60, 235);
            dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), bg, 6.0f);
            dl->AddText(ImVec2(x + 14, y + 10), IM_COL32(255, 255, 255, 255), it.text.c_str());
            y -= 8.0f;
        }
    }
};

// ---------------- 页头 / 分组 ----------------
inline void pageHeader(const char* title, const char* desc = "") {
    ImGui::TextUnformatted(title);
    if (desc && *desc) { ImGui::SameLine(); ImGui::TextDisabled("%s", desc); }
    ImGui::Separator();
}
inline void sectionLabel(const char* text) {
    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.65f, 0.78f, 0.95f, 1), "%s", text);
}

// ---------------- 表格（中文表头/取值） ----------------
inline void renderTable(const sm::Table& t, const char* id, float maxHeight = 320.0f) {
    if (t.size() <= 1) { ImGui::TextDisabled("（暂无数据）"); return; }
    float avail = ImGui::GetContentRegionAvail().y;
    float height = avail < maxHeight ? avail : maxHeight;
    if (height < 80.0f) height = 80.0f;
    if (ImGui::BeginTable(id, static_cast<int>(t[0].size()),
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                              ImGuiTableFlags_SizingStretchProp,
                          ImVec2(0, height))) {
        for (const auto& h : t[0]) ImGui::TableSetupColumn(labelOf(h).c_str());
        ImGui::TableHeadersRow();
        for (size_t r = 1; r < t.size(); ++r) {
            ImGui::TableNextRow();
            for (size_t c = 0; c < t[r].size() && c < t[0].size(); ++c) {
                ImGui::TableSetColumnIndex(static_cast<int>(c));
                ImGui::TextUnformatted(valueOf(t[0][c], t[r][c]).c_str());
            }
        }
        ImGui::EndTable();
    }
}

// 可选中行表格：返回点击的行（1 起，-1 无点击）
inline int renderSelectableTable(const sm::Table& t, const char* id, int selected,
                                 float maxHeight = 320.0f) {
    int clicked = -1;
    if (t.size() <= 1) { ImGui::TextDisabled("（暂无数据）"); return -1; }
    float avail = ImGui::GetContentRegionAvail().y;
    float height = avail < maxHeight ? avail : maxHeight;
    if (height < 80.0f) height = 80.0f;
    if (ImGui::BeginTable(id, static_cast<int>(t[0].size()),
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                              ImGuiTableFlags_SizingStretchProp,
                          ImVec2(0, height))) {
        for (const auto& h : t[0]) ImGui::TableSetupColumn(labelOf(h).c_str());
        ImGui::TableHeadersRow();
        for (size_t r = 1; r < t.size(); ++r) {
            ImGui::TableNextRow();
            if (selected == static_cast<int>(r))
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(50, 90, 140, 130));
            ImGui::TableSetColumnIndex(0);
            bool sel = (selected == static_cast<int>(r));
            if (ImGui::Selectable(valueOf(t[0][0], t[r][0]).c_str(), sel,
                                  ImGuiSelectableFlags_SpanAllColumns))
                clicked = static_cast<int>(r);
            for (size_t c = 1; c < t[r].size() && c < t[0].size(); ++c) {
                ImGui::TableSetColumnIndex(static_cast<int>(c));
                ImGui::TextUnformatted(valueOf(t[0][c], t[r][c]).c_str());
            }
        }
        ImGui::EndTable();
    }
    return clicked;
}

// 结果内联显示（仅当有明确消息时才显示状态行；表格始终渲染）
struct ResultView {
    sm::Result last;
    bool has = false;
    void set(const sm::Result& r) { last = r; has = true; }
    void render(const char* id, float maxHeight = 320.0f, bool fill = false) {
        if (!has) return;
        // 自动加载等无消息的场景不显示状态行，避免满屏“完成”
        if (!last.msg.empty()) {
            if (last.ok)
                ImGui::TextColored(ImVec4(0.3f, 0.8f, 0.4f, 1), "%s", last.msg.c_str());
            else
                ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.4f, 1), "错误：%s", last.msg.c_str());
        }
        if (!last.data.empty()) {
            float h = maxHeight;
            if (fill) h = 1e6f;  // 交给 renderTable 用当前可用高度（自动出现滚动条）
            renderTable(last.data, id, h);
        }
    }
};

// ---------------- 表单 ----------------
struct Buf {
    char data[512] = {0};
    void set(const std::string& s) {
        size_t n = s.size() < sizeof(data) - 1 ? s.size() : sizeof(data) - 1;
        if (n) std::memcpy(data, s.data(), n);
        data[n] = 0;
    }
    std::string str() const { return std::string(data); }
    bool empty() const { return data[0] == 0; }
};

inline void formInput(const char* label, Buf& b, const char* hint = "", bool password = false) {
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    float w = ImGui::CalcTextSize(label).x + 28.0f;
    if (w < 90.0f) w = 90.0f;
    ImGui::SameLine(w);
    ImGui::SetNextItemWidth(-1);
    ImGuiInputTextFlags flags = password ? ImGuiInputTextFlags_Password : 0;
    if (hint && *hint)
        ImGui::InputTextWithHint("##v", hint, b.data, sizeof(b.data), flags);
    else
        ImGui::InputText("##v", b.data, sizeof(b.data), flags);
    ImGui::PopID();
}

inline void formCombo(const char* label, int* selected, const std::vector<std::string>& items) {
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    float w = ImGui::CalcTextSize(label).x + 28.0f;
    if (w < 90.0f) w = 90.0f;
    ImGui::SameLine(w);
    ImGui::SetNextItemWidth(-1);
    int cur = selected ? *selected : 0;
    const char* preview =
        (cur >= 0 && cur < static_cast<int>(items.size())) ? items[cur].c_str() : "";
    if (ImGui::BeginCombo("##combo", preview)) {
        for (int i = 0; i < static_cast<int>(items.size()); ++i)
            if (ImGui::Selectable(items[i].c_str(), cur == i) && selected) *selected = i;
        ImGui::EndCombo();
    }
    ImGui::PopID();
}

// ---------------- 自测 / 样式辅助 ----------------

// 当前应被选中的标签页序号：SM_TAB 环境变量（自动自测）优先；
// 否则读 Alt+1~9（键盘切页）。键盘选择仅在按键后 3 帧内有效，之后作废，
// 以免“锁死”标签、使鼠标点击无法切换。
inline int pendingTabIndex() {
    static const int envWant = [] {
        const char* env = std::getenv("SM_TAB");
        return env ? std::atoi(env) : -1;
    }();
    if (envWant >= 0) return envWant;
    static int pending = -1;
    static int setFrame = -1;
    static int lastFrame = -1;
    const int fc = ImGui::GetFrameCount();
    if (lastFrame != fc) {
        lastFrame = fc;
        if (ImGui::GetIO().KeyAlt) {
            for (int k = 0; k < 9; ++k) {
                if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_1 + k))) {
                    pending = k;
                    setFrame = fc;
                }
            }
        }
        if (pending >= 0 && fc - setFrame > 3) pending = -1;
    }
    return pending;
}

inline ImGuiTabItemFlags debugTabFlag(int index) {
    return pendingTabIndex() == index ? ImGuiTabItemFlags_SetSelected : 0;
}

// 标签栏下方的一行键盘提示（视觉弱化，不抢注意力）。
inline void tabSwitchHint(int count) {
    ImGui::TextDisabled("提示：按 Alt+1~%d 快速切换标签页", count);
}

inline bool dangerButton(const char* label) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.18f, 0.18f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.70f, 0.24f, 0.24f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.12f, 0.12f, 1));
    bool r = ImGui::Button(label);
    ImGui::PopStyleColor(3);
    return r;
}

// 动作名中文表（定义放最后，供 actionCn 使用）
inline std::string actionCn(const std::string& action) {
    static const std::unordered_map<std::string, std::string> m = {
        {"auth.login", "登录"}, {"session.loginRecords", "查看登录记录"},
        {"session.changePassword", "修改密码"}, {"person.info", "查看个人信息"},
        {"score.view", "查看成绩"}, {"stats.personal", "查看学业统计"},
        {"stats.distribution", "查看成绩分布"}, {"student.export", "导出个人成绩"},
        {"teacher.students", "查看学生列表"}, {"teacher.editStudent", "编辑学生信息"},
        {"teacher.setScore", "录入/修改成绩"}, {"teacher.delScore", "删除成绩"},
        {"teacher.ranking", "生成排名"}, {"teacher.stats", "班级统计"},
        {"teacher.export", "导出班级数据"}, {"teacher.import", "导入成绩"},
        {"admin.listUsers", "查看账号列表"}, {"admin.createUsers", "创建账号"},
        {"admin.deleteUsers", "删除账号"}, {"admin.setEnabled", "启用/停用账号"},
        {"admin.resetPassword", "重置密码"}, {"admin.editPerson", "编辑人员信息"},
        {"admin.setScore", "修改成绩"}, {"admin.delScore", "删除成绩"},
        {"admin.setScoreSheet", "批量修改成绩"}, {"admin.setKey", "更换密钥"},
        {"admin.setTtl", "设置令牌有效期"}, {"admin.subject.add", "新增科目"},
        {"admin.subject.edit", "修改科目"}, {"admin.subject.del", "删除科目"},
        {"admin.subject.list", "查看科目"}, {"admin.classList", "查看班级"},
        {"admin.logs.query", "查询日志"}, {"admin.logs.export", "导出日志"},
        {"admin.logs.clear", "清空日志"}, {"admin.backup", "备份数据"},
        {"admin.backupList", "查看备份"}, {"admin.restore", "恢复备份"},
    };
    auto it = m.find(action);
    return it == m.end() ? action : it->second;
}

}  // namespace ui
