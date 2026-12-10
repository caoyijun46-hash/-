// ui_chart.hpp — 自绘图表（无第三方依赖）。
// 设计依据 dataviz 方法：
//  * 分数段是“有序类别”→ 用单色（蓝）有序阶，不用分类色板；已过 validate --ordinal。
//  * 柱状图：细柱、4px 圆角、弱化方格、仅标数值；x 轴标签在柱底内侧，避免裁切。
//  * 分数段分布是 part-to-whole 且 <=6 段 → 单色阶堆叠条（替代饼图，规避 all-pairs 颜色可分性失败）。
#pragma once

#include <cstdio>
#include <string>
#include <vector>

#include "imgui.h"
#include "../core/contract.hpp"

namespace ui {

// 蓝色有序阶（light->dark），5 档，已过 --ordinal 校验（暗色面）
inline ImU32 bandColor(int i) {
    static const ImU32 c[5] = {
        IM_COL32(0xCD, 0xE2, 0xFB, 255), IM_COL32(0x9E, 0xC5, 0xF4, 255),
        IM_COL32(0x6D, 0xA7, 0xEC, 255), IM_COL32(0x39, 0x87, 0xE5, 255),
        IM_COL32(0x18, 0x4F, 0x95, 255),
    };
    return c[i < 0 ? 0 : (i > 4 ? 4 : i)];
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

    // 弱化基线（实线发丝）
    ImU32 axis = IM_COL32(120, 120, 120, 110);
    dl->AddLine(ImVec2(p0.x + padL, p0.y + padT), ImVec2(p0.x + padL, base.y), axis, 1.0f);
    dl->AddLine(ImVec2(p0.x + padL, base.y), ImVec2(p1.x - 8.0f, base.y), axis, 1.0f);
    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize() * 0.82f;
    char ml[16];
    std::snprintf(ml, sizeof(ml), "%d", maxV);
    dl->AddText(font, fs, ImVec2(p0.x + 2, p0.y + padT - 8), IM_COL32(180, 180, 180, 220), ml);

    int n = static_cast<int>(vals.size());
    float slot = plotW / (n > 0 ? n : 1);
    float barW = slot * 0.42f;
    for (int i = 0; i < n; ++i) {
        float cx = p0.x + padL + slot * (i + 0.5f);
        float h = plotH * (vals[i] / static_cast<float>(maxV));
        ImVec2 b0 = ImVec2(cx - barW * 0.5f, base.y - h);
        ImVec2 b1 = ImVec2(cx + barW * 0.5f, base.y);
        dl->AddRectFilled(b0, b1, bandColor(i), 4.0f, ImDrawFlags_RoundCornersTop);
        // x 轴标签贴近柱底（小字号，避免溢出/被裁）
        const std::string& lab = t[i + 1][0];
        ImVec2 ls = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, lab.c_str());
        float ly = base.y + 6.0f;
        if (h > 40.0f) {  // 柱够高时在柱内贴底；浅档用深墨，深档用浅墨
            ImU32 ink = (i <= 1) ? IM_COL32(20, 30, 45, 255) : IM_COL32(245, 245, 245, 255);
            dl->AddText(font, fs, ImVec2(cx - ls.x * 0.5f, base.y - ls.y - 5.0f), ink, lab.c_str());
        } else
            dl->AddText(font, fs, ImVec2(cx - ls.x * 0.5f, ly), IM_COL32(200, 200, 200, 255),
                        lab.c_str());
        // 仅给最大值柱直接标数值（选择性标注，不每点标）
        if (vals[i] > 0 && vals[i] == maxV) {
            char vb[16];
            std::snprintf(vb, sizeof(vb), "%d", vals[i]);
            ImVec2 vs = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, vb);
            dl->AddText(font, fs, ImVec2(cx - vs.x * 0.5f, b0.y - vs.y - 3.0f),
                        IM_COL32(235, 235, 235, 255), vb);
        }
    }
    (void)font;
}

// 分数段分布：单色阶水平堆叠条（part-to-whole），下方图例标名称/人次/占比。
inline void distributionBar(const sm::Table& t, ImVec2 size) {
    if (t.size() < 2) { ImGui::TextDisabled("（无数据）"); return; }
    std::vector<int> vals;
    int total = 0;
    for (size_t i = 1; i < t.size(); ++i) {
        int v = 0;
        try { v = std::stoi(t[i][1]); } catch (...) { v = 0; }
        vals.push_back(v);
        total += v;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##distbar", size);

    const float barH = 34.0f;
    float y0 = p0.y + 6.0f, y1 = y0 + barH;
    float x = p0.x, w = size.x;
    if (total > 0) {
        float gap = 2.0f;  // 段间 2px 表面色间隔
        for (int i = 0; i < static_cast<int>(vals.size()); ++i) {
            if (vals[i] == 0) continue;
            float segW = (w - gap * (vals.size() - 1)) * (vals[i] / static_cast<float>(total));
            ImVec2 a(x, y0), b(x + segW, y1);
            ImU32 col = bandColor(i);
            dl->AddRectFilled(a, b, col, 3.0f);
            // 段内标注占比（仅在放得下时）
            char pct[16];
            std::snprintf(pct, sizeof(pct), "%.0f%%", 100.0 * vals[i] / total);
            float psz = ImGui::CalcTextSize(pct).x;
            if (segW > psz + 16.0f) {
                ImU32 ink = (i <= 1) ? IM_COL32(20, 30, 45, 255) : IM_COL32(245, 245, 245, 255);
                dl->AddText(ImVec2(a.x + (segW - psz) * 0.5f, y0 + 8.0f), ink, pct);
            }
            x += segW + gap;
        }
    } else {
        dl->AddRectFilled(ImVec2(x, y0), ImVec2(x + w, y1), IM_COL32(70, 70, 70, 255), 3.0f);
        dl->AddText(ImVec2(x + 8, y0 + 8), IM_COL32(200, 200, 200, 255), "无成绩");
    }

    // 图例（名称 + 人次 + 占比）：小字号、两列、紧凑行距
    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize() * 0.78f;
    float ly = y1 + 10.0f;
    float colW = w / 2.0f;
    for (size_t i = 1; i < t.size(); ++i) {
        int idx = static_cast<int>(i) - 1;
        float rowX = p0.x + (idx % 2) * colW;
        float rowY = ly + (idx / 2) * 20.0f;
        dl->AddRectFilled(ImVec2(rowX, rowY + 3), ImVec2(rowX + 11, rowY + 14), bandColor(idx), 2.0f);
        char buf[96];
        int v = total > 0 ? std::stoi(t[i][1]) : 0;
        double pct = total > 0 ? 100.0 * v / total : 0.0;
        std::snprintf(buf, sizeof(buf), "%s  %d 人次  %.1f%%", t[i][0].c_str(), v, pct);
        dl->AddText(font, fs, ImVec2(rowX + 17, rowY), IM_COL32(210, 210, 210, 255), buf);
    }
}

}  // namespace ui
