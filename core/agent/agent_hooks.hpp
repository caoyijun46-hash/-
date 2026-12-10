// agent_hooks.hpp — 内置自然语言助手所需的抽象接口。
//
// 设计要点：GUI 内的 agent 通过 *一个* 可插拔的对话接口与 LLM 通信，
// 该接口由外部实现（后续从外部接口/配置提供 URL 与 key）。core 不绑定任何具体后端，
// 也不联网；所有网络与密钥由外部实现负责。
//
// 一次交互的数据流：
//   用户自然语言 ──► LlmClient（外部实现）──► 工具调用：sm::ActionTool::invoke(App, token, action, params)
//   （工具就是 system.actions 列出的业务动作，权限与手动操作完全一致）
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "../contract.hpp"

namespace sm {
class App;
}

namespace sm::agent {

// ---- LLM 对话接口（外部实现）----
struct ChatMessage {
    std::string role;     // "system" | "user" | "assistant" | "tool"
    std::string content;
    std::string toolName;    // role=="tool" 时的工具名（线上名）
    std::string toolCallId;  // role=="tool" 时回填的调用 id
    std::string toolCallsJson;  // role=="assistant" 且含工具调用时的原始 tool_calls JSON 数组
};

struct ToolCall {
    std::string name;      // 线上工具名（如 score_view）
    std::string id;        // 工具调用 id（回填 tool 消息用）
    std::unordered_map<std::string, std::string> args;
};

struct ChatResponse {
    std::string assistantText;           // 给用户看的自然语言回复
    std::vector<ToolCall> toolCalls;     // 需要执行的动作（可空）
    std::string assistantToolCallsJson;  // 原始 tool_calls 数组 JSON（回放给模型用）
};

// 外部实现此接口完成一次真实对话（含网络请求、模型选择、密钥管理）。
class LlmClient {
public:
    virtual ~LlmClient() = default;
    // 传入完整消息历史与可用工具的 JSON 描述，返回模型回复与被请求的工具调用。
    virtual ChatResponse chat(const std::vector<ChatMessage>& history,
                              const std::string& toolsJson) = 0;
};

// ---- 业务工具：把动作注册表暴露成 LLM 可调用的工具 ----
// 调用完全走 App::dispatch，令牌与权限和手动操作一致，agent 不会越权。
class ActionTool {
public:
    // 生成 toolsJson（OpenAI function 格式，供 LlmClient 传给模型）。
    static std::string toolsJson(const App& app, Level who);

    // 执行一个动作，返回给模型观察的结果（自然语言化的简短摘要 + 表格文本）。
    // wireNameOut/callIdOut 回填本次调用的线上名与 id（用于构造 tool 回复消息）。
    static std::string invoke(App& app, const std::string& token, const ToolCall& call,
                              std::string* wireNameOut = nullptr, std::string* callIdOut = nullptr);

    // 动作名 <-> 线上工具名（'.' <-> '_'）
    static std::string toWire(const std::string& action);
    static std::string fromWire(const std::string& wire);
};

}  // namespace sm::agent
