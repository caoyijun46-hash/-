// assistant.hpp — GUI 内置自然语言助手：把 LlmClient 与业务工具串成一次交互。
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../contract.hpp"
#include "agent_hooks.hpp"
#include "../app.hpp"

namespace sm::agent {

// 一次完整的“自然语言 → 工具调用 → 再总结”循环（最多若干轮）。
struct TurnLog {
    std::string role;          // "user" / "assistant" / "tool"
    std::string text;
    std::string toolName;      // tool 消息
    std::string toolCallId;    // tool 消息
    std::string toolCallsJson; // assistant 消息（含工具调用）
};

class Assistant {
public:
    Assistant(App& app, std::string token, std::unique_ptr<LlmClient> client, Level who)
        : app_(app), token_(std::move(token)), client_(std::move(client)), who_(who) {}

    bool ready() const { return client_ != nullptr; }

    // 输入一条用户消息，跑完工具循环，返回最终助手文本。history_ 会自动维护。
    std::string ask(const std::string& userText);

    const std::vector<TurnLog>& history() const { return history_; }
    void clearHistory() { history_.clear(); }

private:
    App& app_;
    std::string token_;
    std::unique_ptr<LlmClient> client_;
    Level who_;
    std::vector<TurnLog> history_;
};

}  // namespace sm::agent
