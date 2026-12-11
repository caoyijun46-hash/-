// ui_assistant.hpp — 内置自然语言助手面板（后台线程请求，避免界面冻结）。
#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <thread>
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

    std::thread worker;
    std::atomic<bool> done{false};
    std::string pendingAnswer;

    AssistantPanel(sm::App& app, const std::string& token, std::unique_ptr<sm::agent::LlmClient> client,
                   sm::Level who)
        : assistant(app, token, std::move(client), who) {}

    ~AssistantPanel() {
        if (worker.joinable()) worker.join();
    }

    void render() {
        ImGui::TextWrapped("用自然语言描述要做的操作，例如“导出2023级1班的成绩单”。");
        if (!assistant.ready())
            ImGui::TextColored(ImVec4(1, 0.7f, 0.2f, 1),
                               "未配置语言模型：请在 data/agent.ini 填写 endpoint、key、model 后重新登录。");

        // 收取后台结果
        if (done.load()) {
            done.store(false);
            if (worker.joinable()) worker.join();
            output = pendingAnswer;
            busy = false;
        }

        ImGui::Separator();
        ImGui::BeginChild("##hist", ImVec2(0, ImGui::GetContentRegionAvail().y - 90.0f), true);
        for (const auto& h : assistant.history()) {
            if (h.role == "tool") {
                // 工具回显可能很长，自动折行，避免被右侧裁断
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("[工具] %s", h.text.c_str());
                ImGui::PopStyleColor();
                continue;
            }
            ImVec4 col = h.role == "user" ? ImVec4(0.5f, 0.8f, 1, 1) : ImVec4(0.9f, 0.9f, 0.9f, 1);
            ImGui::PushStyleColor(ImGuiCol_Text, col);
            ImGui::TextWrapped("[%s] %s", h.role == "user" ? "我" : "助手", h.text.c_str());
            ImGui::PopStyleColor();
        }
        if (busy) ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "助手正在思考…（可稍候，界面不会卡住）");
        ImGui::EndChild();

        ImGui::BeginDisabled(busy || !assistant.ready());
        bool submit = ImGui::InputTextWithHint("##ask", "输入指令，回车发送", input, sizeof(input),
                                               ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        submit |= ImGui::Button("发送");
        ImGui::EndDisabled();

        if (submit && input[0] != 0 && !busy && assistant.ready()) {
            std::string q = input;
            input[0] = 0;
            busy = true;
            if (worker.joinable()) worker.join();
            done.store(false);
            worker = std::thread([this, q]() {
                pendingAnswer = assistant.ask(q);
                done.store(true);
            });
        }
    }
};

}  // namespace ui
