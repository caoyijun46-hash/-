#include "assistant.hpp"

namespace sm::agent {

std::string Assistant::ask(const std::string& userText) {
    if (!client_) return "（未配置语言模型接口）";
    const int kMaxRounds = 6;
    const std::string tools = ActionTool::toolsJson(app_, who_);

    std::vector<ChatMessage> msgs;
    msgs.push_back({"system",
                    "你是成绩管理系统内置助手。只能通过提供的工具完成操作，不要编造数据；"
                    "参数名按工具定义传。回答使用中文，简洁准确。",
                    "", "", ""});

    // 回放历史（保持 OpenAI 的 assistant(tool_calls) + tool 配对结构）
    for (const auto& h : history_) {
        ChatMessage m;
        if (h.role == "tool") {
            m.role = "tool";
            m.content = h.text;
            m.toolName = h.toolName;
            m.toolCallId = h.toolCallId;
            msgs.push_back(std::move(m));
        } else if (h.role == "assistant" && !h.toolCallsJson.empty()) {
            m.role = "assistant";
            m.content = h.text;
            m.toolCallsJson = h.toolCallsJson;
            msgs.push_back(std::move(m));
        } else {
            m.role = h.role;
            m.content = h.text;
            msgs.push_back(std::move(m));
        }
    }
    msgs.push_back({"user", userText, "", "", ""});
    history_.push_back({"user", userText, "", "", ""});

    for (int round = 0; round < kMaxRounds; ++round) {
        ChatResponse resp = client_->chat(msgs, tools);
        if (resp.toolCalls.empty()) {
            history_.push_back({"assistant", resp.assistantText, "", "", ""});
            return resp.assistantText;
        }
        // 记录带工具调用的助手消息（用于回放）
        history_.push_back({"assistant", resp.assistantText, "", "",
                            resp.assistantToolCallsJson});
        ChatMessage am;
        am.role = "assistant";
        am.content = resp.assistantText;
        am.toolCallsJson = resp.assistantToolCallsJson;
        msgs.push_back(std::move(am));

        for (const auto& call : resp.toolCalls) {
            std::string wireName, callId;
            std::string obs = ActionTool::invoke(app_, token_, call, &wireName, &callId);
            history_.push_back({"tool", obs, wireName, callId, ""});
            ChatMessage tm;
            tm.role = "tool";
            tm.content = obs;
            tm.toolName = wireName;
            tm.toolCallId = callId;
            msgs.push_back(std::move(tm));
        }
    }
    const std::string stop = "（已达到最大工具调用轮数，请补充说明）";
    history_.push_back({"assistant", stop, "", "", ""});
    return stop;
}

}  // namespace sm::agent
