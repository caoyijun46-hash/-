// llm_parse_test.cpp — 离线验证 OpenAI 兼容响应解析（用真实 DeepSeek 响应做固定输入）。
#include "core/agent/http_llm_client.hpp"

#include <cstdio>
#include <string>

static int g_fail = 0;
#define CHECK(c) do { if(!(c)){ std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); ++g_fail; } } while(0)

int main() {
    // 1) 纯文本响应
    {
        const std::string body =
            R"({"choices":[{"index":0,"message":{"role":"assistant","content":"你好"},"finish_reason":"stop"}]})";
        auto r = sm::agent::parseOpenAiResponse(body);
        CHECK(r.assistantText == "你好");
        CHECK(r.toolCalls.empty());
    }
    // 2) 真实 DeepSeek tool_calls 响应
    {
        const std::string body = R"({"choices":[{"index":0,"message":{"role":"assistant","content":"","tool_calls":[{"index":0,"id":"call_00_SUZmxQ3qTxLiLG5ZfQoF7568","type":"function","function":{"name":"score_view","arguments":"{\"id\": \"S001\"}"}}]},"finish_reason":"tool_calls"}]})";
        auto r = sm::agent::parseOpenAiResponse(body);
        CHECK(r.toolCalls.size() == 1);
        if (!r.toolCalls.empty()) {
            CHECK(r.toolCalls[0].name == "score_view");
            CHECK(r.toolCalls[0].id == "call_00_SUZmxQ3qTxLiLG5ZfQoF7568");
            CHECK(r.toolCalls[0].args.count("id") == 1);
            CHECK(r.toolCalls[0].args["id"] == "S001");
        }
        CHECK(r.assistantToolCallsJson.find("score_view") != std::string::npos);
    }
    // 3) 名称/动作双向映射
    {
        CHECK(sm::agent::ActionTool::toWire("teacher.setScore") == "teacher_setScore");
        CHECK(sm::agent::ActionTool::fromWire("teacher_setScore") == "teacher.setScore");
    }
    // 4) 多参数、含数字与嵌套
    {
        const std::string body = R"({"choices":[{"message":{"content":"","tool_calls":[{"id":"c1","type":"function","function":{"name":"teacher_setScore","arguments":"{\"id\":\"S002\",\"subject\":\"数学\",\"value\":88}"}}]}}]})";
        auto r = sm::agent::parseOpenAiResponse(body);
        CHECK(r.toolCalls.size() == 1);
        if (!r.toolCalls.empty()) {
            CHECK(r.toolCalls[0].args["id"] == "S002");
            CHECK(r.toolCalls[0].args["subject"] == "数学");
            CHECK(r.toolCalls[0].args["value"] == "88");
        }
    }
    if (g_fail == 0) { std::printf("ALL LLM PARSE TESTS PASSED\n"); return 0; }
    std::printf("%d FAILED\n", g_fail);
    return 1;
}
