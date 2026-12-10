// ui_assistant.hpp — 内置自然语言助手面板。
// 走 core/agent 的 Assistant + LlmClient 抽象；未配置接口时提示。
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "imgui.h"
#include "../core/app.hpp"
#include "../core/agent/assistant.hpp"

namespace ui {

struct AssistantPanel {
    sm::agent::Assistant assistant;
    char input[512] = {0};
    std::string output;
    bool busy = false;

    AssistantPanel(sm::App& app, const std::string& token, std::unique_ptr<sm::agent::LlmClient> client,
                   sm::Level who)
        : assistant(app, token, std::move(client), who) {}

    void render() {
        ImGui::TextWrapped("用自然语言描述你要做的事，例如“导出2023级1班的成绩单”。");
        if (!assistant.ready())
            ImGui::TextColored(ImVec4(1, 0.7f, 0.2f, 1),
                               "未配置语言模型接口。可在 config/agent.ini 中填写 endpoint 与 key。");
        ImGui::Separator();
        for (const auto& h : assistant.history()) {
            ImVec4 col = h.role == "user" ? ImVec4(0.5f, 0.8f, 1, 1)
                       : h.role == "tool" ? ImVec4(0.6f, 0.6f, 0.6f, 1)
                                          : ImVec4(0.9f, 0.9f, 0.9f, 1);
            ImGui::TextColored(col, "[%s] %s", h.role.c_str(), h.text.c_str());
        }
        ImGui::Separator();
        bool submit = ImGui::InputText("##ask", input, sizeof(input),
                                       ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        submit |= ImGui::Button("发送");
        if (submit && input[0] != 0 && !busy) {
            busy = true;
            output = assistant.ask(input);
            input[0] = 0;
            busy = false;
        }
        if (!output.empty()) {
            ImGui::Separator();
            ImGui::TextWrapped("%s", output.c_str());
        }
    }
};

}  // namespace ui
