// http_llm_client.hpp — LLM 对话接口的 HTTP 实现（OpenAI 兼容）。
// 端点/密钥从外部配置提供，core 不硬编码任何服务或密钥。
#pragma once

#include <string>

#include "agent_hooks.hpp"

namespace sm::agent {

class HttpLlmClient : public LlmClient {
public:
    HttpLlmClient(std::string endpoint, std::string apiKey, std::string model)
        : endpoint_(std::move(endpoint)), apiKey_(std::move(apiKey)), model_(std::move(model)) {}

    ChatResponse chat(const std::vector<ChatMessage>& history,
                      const std::string& toolsJson) override;

private:
    std::string buildRequestBody(const std::vector<ChatMessage>& history,
                                 const std::string& toolsJson) const;
    ChatResponse parseResponse(const std::string& body) const;

    std::string endpoint_;
    std::string apiKey_;
    std::string model_;
};

// 解析 OpenAI 兼容响应体（独立函数，便于离线单测，无需网络）。
ChatResponse parseOpenAiResponse(const std::string& body);

}  // namespace sm::agent
