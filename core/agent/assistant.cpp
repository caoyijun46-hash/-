#include "assistant.hpp"

namespace sm::agent {

std::string Assistant::ask(const std::string& userText) {
    if (!client_) return "（未配置语言模型接口）";
    const int kMaxRounds = 6;
    const std::string tools = ActionTool::toolsJson(app_, who_);

    std::vector<ChatMessage> msgs;
    // 系统提示：只允许用给定工具，权限与当前登录一致。
    msgs.push_back({"system",
                    "你是成绩管理系统内置助手。只能通过提供的工具完成操作；"
                    "回答使用中文，简洁准确；涉破坏性操作前提示用户确认。",
                    ""});
    for (const auto& h : history_) {
        if (h.role == "tool") msgs.push_back({"tool", h.text, ""});
        else msgs.push_back({h.role, h.text, ""});
    }
    msgs.push_back({"user", userText, ""});
    history_.push_back({"user", userText});

    for (int round = 0; round < kMaxRounds; ++round) {
        ChatResponse resp = client_->chat(msgs, tools);
        if (resp.toolCalls.empty()) {
            history_.push_back({"assistant", resp.assistantText});
            return resp.assistantText;
        }
        // 先记录助手的意图文本（如有），再执行工具
        if (!resp.assistantText.empty()) {
            history_.push_back({"assistant", resp.assistantText});
            msgs.push_back({"assistant", resp.assistantText, ""});
        }
        for (const auto& call : resp.toolCalls) {
            std::string obs = ActionTool::invoke(app_, token_, call);
            history_.push_back({"tool", "[" + call.name + "] " + obs});
            msgs.push_back({"tool", obs, call.name});
        }
    }
    const std::string stop = "（已达到最大工具调用轮数，请补充说明）";
    history_.push_back({"assistant", stop});
    return stop;
}

}  // namespace sm::agent
