// ui_chart.hpp — 自绘图表（无第三方依赖）。
// 设计依据 dataviz 方法：
//  * 分数段是有序类别，其顺序已由 x 轴表达，故柱体用单一色，不再用颜色重复编码顺序。
//  * 柱状图：轴下方标分数段、每根柱直接标人数（仅 5 根，全标比只标最高更易读）；
//    y 轴标 0 与上限，弱化网格；无叠加图例。
#pragma once

#include <cstdio>
#include <string>
#include <vector>

#include "imgui.h"
#include "../core/contract.hpp"

namespace ui {

// 单一蓝色（柱体）。有序信息交给 x 轴，颜色不承担编码。
inline ImU32 barColor() { return IM_COL32(0x39, 0x87, 0xE5, 255); }

// t 形如 { {"分数段","人数"}, {"<60","3"}, ... }
inline void barChart(const sm::Table& t, ImVec2 size) {
    if (t.size() < 2) { ImGui::TextUnformatted("暂无成绩"); return; }
    const int n = static_cast<int>(t.size()) - 1;
    std::vector<int> vals(n, 0);
    int maxV = 0;
    for (int i = 0; i < n; ++i) {
        try { vals[i] = std::stoi(t[i + 1][1]); } catch (...) { vals[i] = 0; }
        if (vals[i] > maxV) maxV = vals[i];
    }
    const int yMax = maxV > 0 ? maxV : 1;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##barchart", size);
    ImVec2 p1 = ImVec2(p0.x + size.x, p0.y + size.y);

    const float padL = 44.0f, padR = 14.0f, padT = 20.0f, padB = 42.0f;
    float plotW = size.x - padL - padR;
    float plotH = size.y - padT - padB;
    if (plotW < 60.0f || plotH < 40.0f) return;
    ImVec2 base(p0.x + padL, p1.y - padB);

    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize() * 0.88f;
    const ImU32 axisCol = IM_COL32(110, 110, 110, 130);
    const ImU32 gridCol = IM_COL32(110, 110, 110, 55);
    const ImU32 mutedInk = IM_COL32(170, 170, 170, 255);
    const ImU32 valueInk = IM_COL32(232, 232, 232, 255);

    // 网格 + y 轴刻度（0 与上限），弱化
    for (int tick = 0; tick <= 1; ++tick) {
        int v = tick == 0 ? 0 : yMax;
        float y = base.y - plotH * (v / static_cast<float>(yMax));
        dl->AddLine(ImVec2(base.x, y), ImVec2(p1.x - padR, y), tick ? gridCol : axisCol, 1.0f);
        char lab[16];
        std::snprintf(lab, sizeof(lab), "%d", v);
        ImVec2 ls = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, lab);
        dl->AddText(font, fs, ImVec2(base.x - ls.x - 8.0f, y - ls.y * 0.5f), mutedInk, lab);
    }

    float slot = plotW / (n > 0 ? n : 1);
    float barW = slot * 0.52f;
    for (int i = 0; i < n; ++i) {
        float cx = base.x + slot * (i + 0.5f);
        float h = plotH * (vals[i] / static_cast<float>(yMax));
        if (vals[i] > 0) {
            ImVec2 b0(cx - barW * 0.5f, base.y - h);
            ImVec2 b1(cx + barW * 0.5f, base.y);
            dl->AddRectFilled(b0, b1, barColor(), 4.0f, ImDrawFlags_RoundCornersTop);
        }
        // 每根柱直接标人数（柱顶上方；0 值时也立在基线上方，避免压在 x 轴线上）
        char vb[16];
        std::snprintf(vb, sizeof(vb), "%d", vals[i]);
        ImVec2 vs = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, vb);
        dl->AddText(font, fs, ImVec2(cx - vs.x * 0.5f, base.y - h - vs.y - 4.0f), valueInk, vb);
        // x 轴下方标分数段
        const std::string& lab = t[i + 1][0];
        ImVec2 ls = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, lab.c_str());
        dl->AddText(font, fs, ImVec2(cx - ls.x * 0.5f, base.y + 8.0f), mutedInk, lab.c_str());
    }
}

}  // namespace ui

