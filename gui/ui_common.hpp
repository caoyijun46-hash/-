// ui_common.hpp — GUI 公共件：中文字体、表格渲染、消息提示、输入缓存。
#pragma once

#include <cstdlib>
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

// ---- 全局状态 ----
struct MessageBox {
    std::string title;
    std::string text;
    bool open = false;
    bool isError = false;
    void show(std::string t, std::string m, bool err = false) {
        title = std::move(t);
        text = std::move(m);
        isError = err;
        open = true;
    }
};

// 一行表格：直接渲染 sm::Table。
inline void renderTable(const sm::Table& t, const char* id, float maxHeight = 320.0f) {
    if (t.empty()) {
        ImGui::TextDisabled("（无数据）");
        return;
    }
    float avail = ImGui::GetContentRegionAvail().y;
    float height = avail < maxHeight ? avail : maxHeight;
    if (height < 80.0f) height = 80.0f;
    if (ImGui::BeginTable(id, static_cast<int>(t[0].size()),
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                              ImGuiTableFlags_SizingStretchProp,
                          ImVec2(0, height))) {
        for (const auto& h : t[0]) ImGui::TableSetupColumn(h.c_str());
        ImGui::TableHeadersRow();
        for (size_t r = 1; r < t.size(); ++r) {
            ImGui::TableNextRow();
            for (size_t c = 0; c < t[r].size(); ++c) {
                ImGui::TableSetColumnIndex(static_cast<int>(c));
                ImGui::TextUnformatted(t[r][c].c_str());
            }
        }
        ImGui::EndTable();
    }
}

// 倒序渲染（最新行在上，不改原数据）
inline void renderTableReversed(const sm::Table& t, const char* id, float maxHeight = 420.0f) {
    if (t.empty()) { ImGui::TextDisabled("（无数据）"); return; }
    sm::Table rev;
    rev.reserve(t.size());
    rev.push_back(t[0]);
    for (size_t i = t.size(); i-- > 1;) rev.push_back(t[i]);
    renderTable(rev, id, maxHeight);
}

// 结果提示（成功绿色 / 失败红色）
struct ResultView {
    sm::Result last;
    bool has = false;
    void set(const sm::Result& r) { last = r; has = true; }
    void render(const char* id, float maxHeight = 320.0f) {
        if (!has) return;
        if (last.ok)
            ImGui::TextColored(ImVec4(0.3f, 0.8f, 0.4f, 1), "%s", last.msg.empty() ? "完成" : last.msg.c_str());
        else
            ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.4f, 1), "错误：%s", last.msg.c_str());
        if (!last.data.empty()) renderTable(last.data, id, maxHeight);
    }
};

// 结果提示 + 倒序表格（日志用：最新在最上）
inline void renderResultReversed(const ResultView& rv, const char* id) {
    if (!rv.has) return;
    if (rv.last.ok)
        ImGui::TextColored(ImVec4(0.3f, 0.8f, 0.4f, 1), "%s", rv.last.msg.empty() ? "完成" : rv.last.msg.c_str());
    else
        ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.4f, 1), "错误：%s", rv.last.msg.c_str());
    if (!rv.last.data.empty()) renderTableReversed(rv.last.data, id);
}

// 输入参数容器：把 UI 输入映射成 Request.params
struct Params {
    std::unordered_map<std::string, std::string> m;
    void clear() { m.clear(); }
    void set(const std::string& k, const std::string& v) { m[k] = v; }
    sm::Request toRequest(const std::string& action) const {
        sm::Request r;
        r.action = action;
        for (const auto& kv : m)
            if (!kv.second.empty()) r.params[kv.first] = kv.second;
        return r;
    }
};

// 缓存一行字符串用于 InputText（ImGui 需要可写缓冲）
struct Buf {
    char data[512] = {0};
    void set(const std::string& s) {
        size_t n = s.size() < sizeof(data) - 1 ? s.size() : sizeof(data) - 1;
        for (size_t i = 0; i < n; ++i) data[i] = s[i];
        data[n] = 0;
    }
    std::string str() const { return std::string(data); }
};

// 统一表单行：左侧标签，右侧定宽输入框（比 ImGui 默认的“标签在右、框铺满”更好用）
inline void formInput(const char* label, Buf& b, bool password = false) {
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    ImGui::SameLine(300.0f);
    ImGui::SetNextItemWidth(400.0f);
    ImGui::InputText(password ? "##pw" : "##v", b.data, sizeof(b.data),
                     password ? ImGuiInputTextFlags_Password : 0);
    ImGui::PopID();
}

// 统一表单下的下拉：标签在左，下拉在右
inline void formCombo(const char* label, const char* preview, std::initializer_list<const char*> items,
                      int* selected) {
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    ImGui::SameLine(300.0f);
    ImGui::SetNextItemWidth(400.0f);
    if (ImGui::BeginCombo("##combo", preview)) {
        int i = 0;
        for (const char* it : items) {
            if (ImGui::Selectable(it, selected && *selected == i)) {
                if (selected) *selected = i;
            }
            ++i;
        }
        ImGui::EndCombo();
    }
    ImGui::PopID();
}

// 自测辅助：SM_TAB=<标签名> 时，启动前几帧强制选中该标签页（仅用于无头截图自测）
inline ImGuiTabItemFlags debugTabFlag(int index) {
    static const int want = [] {
        const char* env = std::getenv("SM_TAB");
        return env ? std::atoi(env) : -1;
    }();
    return want == index ? ImGuiTabItemFlags_SetSelected : 0;
}

// 表单按钮行：统一缩进，按钮同一行
inline void formButtonsBegin() { ImGui::Dummy(ImVec2(0, 2)); }
inline void formButtonRow() { ImGui::NewLine(); }



// 通用修改密码组件（任何登录用户都可调用，按 token 自取账号）
inline void changePasswordBox(sm::App& app, const std::string& token) {
    static Buf oldP, newP;
    static ResultView rv;
    ImGui::Text("修改密码");
    formInput("旧密码", oldP, true);
    formInput("新密码（≥6位）", newP, true);
    if (ImGui::Button("修改密码")) {
        sm::Request r = req("session.changePassword");
        r.params["oldPassword"] = oldP.str();
        r.params["newPassword"] = newP.str();
        rv.set(app.dispatch(token, r));
        if (rv.last.ok) { oldP.set(""); newP.set(""); }
    }
    rv.render("pwd_change_tbl", 160.0f);
}

}  // namespace ui
