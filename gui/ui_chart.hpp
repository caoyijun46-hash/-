// ui_chart.hpp — 自绘图表（无第三方依赖）：分数段柱状图与分布饼图。
// 颜色取自已验证的分类色板（暗色），每段直接标注数值，避免仅靠颜色区分。
#pragma once

#include <string>
#include <vector>

#include "imgui.h"
#include "../core/contract.hpp"

namespace ui {

// 暗色背景上通过校验的分类色（蓝/橙/青/黄/品红）
inline ImU32 bandColor(int i) {
    static const ImU32 colors[5] = {
        IM_COL32(0x39, 0x87, 0xE5, 255), IM_COL32(0xD9, 0x59, 0x26, 255),
        IM_COL32(0x19, 0x9E, 0x70, 255), IM_COL32(0xC9, 0x85, 0x00, 255),
        IM_COL32(0xD5, 0x51, 0x81, 255),
    };
    return colors[i % 5];
}

// t 形如 { {"分数段","人数"}, {"<60","3"}, ... }
inline void barChart(const sm::Table& t, ImVec2 size) {
    if (t.size() < 2) { ImGui::TextDisabled("（无数据）"); return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##barchart", size);
    ImVec2 p1 = ImVec2(p0.x + size.x, p0.y + size.y);

    int maxV = 1;
    std::vector<int> vals;
    for (size_t i = 1; i < t.size(); ++i) {
        int v = 0;
        try { v = std::stoi(t[i][1]); } catch (...) { v = 0; }
        vals.push_back(v);
        if (v > maxV) maxV = v;
    }

    const float padL = 34.0f, padB = 30.0f, padT = 20.0f;
    float plotW = size.x - padL - 8.0f;
    float plotH = size.y - padB - padT;
    ImVec2 base = ImVec2(p0.x + padL, p1.y - padB);

    // 坐标基线（弱化）
    dl->AddLine(ImVec2(p0.x + padL, p0.y + padT), ImVec2(p0.x + padL, base.y),
                IM_COL32(120, 120, 120, 120), 1.0f);
    dl->AddLine(ImVec2(p0.x + padL, base.y), ImVec2(p1.x - 8.0f, base.y),
                IM_COL32(120, 120, 120, 120), 1.0f);
    // y 轴最大刻度
    char maxLabel[16];
    std::snprintf(maxLabel, sizeof(maxLabel), "%d", maxV);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.82f, ImVec2(p0.x + 2, p0.y + padT - 8),
                IM_COL32(200, 200, 200, 200), maxLabel);

    int n = static_cast<int>(vals.size());
    float slot = plotW / (n > 0 ? n : 1);
    float barW = slot * 0.45f;
    for (int i = 0; i < n; ++i) {
        float cx = p0.x + padL + slot * (i + 0.5f);
        float h = plotH * (vals[i] / static_cast<float>(maxV));
        ImVec2 b0 = ImVec2(cx - barW * 0.5f, base.y - h);
        ImVec2 b1 = ImVec2(cx + barW * 0.5f, base.y);
        dl->AddRectFilled(b0, b1, bandColor(i), 4.0f, ImDrawFlags_RoundCornersTop);
        ImFont* font = ImGui::GetFont();
        const float fs = ImGui::GetFontSize() * 0.82f;
        // 分类标签：贴在柱底内部（不占外部空间，避免被裁）
        const std::string& lab = t[i + 1][0];
        ImVec2 ls = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, lab.c_str());
        dl->AddText(font, fs, ImVec2(cx - ls.x * 0.5f, base.y - ls.y - 5.0f),
                    IM_COL32(245, 245, 245, 255), lab.c_str());
        // 数值：标在柱顶上方
        char vbuf[16];
        std::snprintf(vbuf, sizeof(vbuf), "%d", vals[i]);
        ImVec2 vs = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, vbuf);
        dl->AddText(font, fs, ImVec2(cx - vs.x * 0.5f, b0.y - vs.y - 4.0f),
                    IM_COL32(235, 235, 235, 255), vbuf);
    }
}

// 饼图 + 右侧图例（每段显示名称、数量、占比）
inline void pieChart(const sm::Table& t, ImVec2 size) {
    if (t.size() < 2) { ImGui::TextDisabled("（无数据）"); return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##piechart", size);

    std::vector<int> vals;
    int total = 0;
    for (size_t i = 1; i < t.size(); ++i) {
        int v = 0;
        try { v = std::stoi(t[i][1]); } catch (...) { v = 0; }
        vals.push_back(v);
        total += v;
    }
    float radius = size.y * 0.42f;
    ImVec2 center = ImVec2(p0.x + radius + 12.0f, p0.y + size.y * 0.5f);

    if (total <= 0) {
        dl->AddCircle(center, radius, IM_COL32(120, 120, 120, 200), 48, 1.0f);
        dl->AddText(ImVec2(center.x - 24, center.y - 8), IM_COL32(200, 200, 200, 255), "无成绩");
    } else {
        float start = -1.5707963f;  // 从 12 点方向开始
        const float gap = 0.012f;   // 2px 级间隔（弧度，视觉近似）
        for (int i = 0; i < static_cast<int>(vals.size()); ++i) {
            if (vals[i] == 0) continue;
            float sweep = 6.2831853f * (vals[i] / static_cast<float>(total));
            float a0 = start + gap * 0.5f;
            float a1 = start + sweep - gap * 0.5f;
            if (a1 < a0) a1 = a0 + 0.001f;
            dl->PathArcTo(center, radius, a0, a1, 48);
            dl->PathLineTo(center);
            dl->PathFillConvex(bandColor(i));
            start += sweep;
        }
    }

    // 图例：色块 + 名称 + 数量 + 占比
    float lx = center.x + radius + 28.0f;
    float ly = p0.y + 16.0f;
    for (size_t i = 1; i < t.size(); ++i) {
        dl->AddRectFilled(ImVec2(lx, ly + 2), ImVec2(lx + 14, ly + 16), bandColor(static_cast<int>(i) - 1), 3.0f);
        char buf[96];
        int v = total > 0 ? static_cast<int>(std::stoi(t[i][1])) : 0;
        double pct = total > 0 ? 100.0 * v / total : 0.0;
        std::snprintf(buf, sizeof(buf), "%s    %d 人   %.1f%%", t[i][0].c_str(), v, pct);
        dl->AddText(ImVec2(lx + 22, ly), IM_COL32(220, 220, 220, 255), buf);
        ly += 26.0f;
    }
}

}  // namespace ui
