// agent_mock_test.cpp — 验证内置助手的工具循环（无需网络）。
// Mock LlmClient 第一轮请求工具调用，第二轮返回自然语言总结。
#include "core/app.hpp"
#include "core/agent/assistant.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;

static int g_fail = 0;
#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);             \
            ++g_fail;                                                               \
        }                                                                           \
    } while (0)

// 脚本化 LLM：第一次返回工具调用，第二次返回总结
class MockLlm : public sm::agent::LlmClient {
public:
    int calls = 0;
    sm::agent::ChatResponse chat(const std::vector<sm::agent::ChatMessage>& history,
                                 const std::string& toolsJson) override {
        ++calls;
        sm::agent::ChatResponse r;
        CHECK(!toolsJson.empty());
        CHECK(!history.empty());
        if (calls == 1) {
            sm::agent::ToolCall tc;
            tc.name = "person.info";
            r.toolCalls.push_back(tc);
            r.assistantText = "我先查一下你的个人信息。";
        } else {
            // 检查工具结果已回到历史中
            bool sawTool = false;
            for (const auto& m : history)
                if (m.role == "tool") sawTool = true;
            CHECK(sawTool);
            r.assistantText = "你的个人信息如下（见工具结果）。";
        }
        return r;
    }
};

// 准备一份干净数据
static void setupData() {
    fs::remove_all("data");
    fs::remove_all("backups");
    fs::remove_all("exports");
    fs::create_directories("data");
    auto w = [](const std::string& p, const std::string& s) {
        std::FILE* f = std::fopen(p.c_str(), "wb");
        std::fwrite(s.data(), 1, s.size(), f);
        std::fclose(f);
    };
    w("data/user.txt", "A001|admin123|3|1\nT001|123456|2|1\nT002|123456|2|1\nS001|123456|1|1\nS002|123456|1|1\nS003|123456|1|1\n");
    w("data/student.txt", "S001|张三|男|13800000001|2023|1\nS002|李四|女|13800000002|2023|1\nS003|王五|男|13800000003|2023|2\n");
    w("data/teacher.txt", "T001|王老师|男|13900000001|2023:1\nT002|李老师|女|13900000002|2023:2\n");
    w("data/score.txt", "S001|语文:88,数学:92\nS002|语文:72,数学:65\nS003|语文:95,数学:98\n");
    w("data/config.txt", "语文|0|100|3\n数学|0|100|4\n英语|0|100|2\nkey=test-key\nttl=1800\n");
}

int main() {
    // 在独立沙箱目录运行，避免污染仓库 data/
    std::error_code ec;
    fs::path sandbox = fs::current_path() / ".agent_test_sandbox";
    fs::remove_all(sandbox, ec);
    fs::create_directories(sandbox, ec);
    fs::current_path(sandbox, ec);
    setupData();
    sm::App app;
    CHECK(app.loadAll());
    sm::AuthResult login = app.login("S001", "123456");
    CHECK(login.ok);

    auto* mock = new MockLlm();
    sm::agent::Assistant assistant(app, login.token,
                                   std::unique_ptr<sm::agent::LlmClient>(mock), sm::Level::Student);
    CHECK(assistant.ready());

    std::string answer = assistant.ask("帮我看看我的资料");
    CHECK(!answer.empty());
    CHECK(mock->calls == 2);

    // 历史应包含 user / assistant / tool / assistant
    int users = 0, tools = 0;
    for (const auto& h : assistant.history()) {
        if (h.role == "user") ++users;
        if (h.role == "tool") ++tools;
    }
    CHECK(users >= 1);
    CHECK(tools >= 1);

    // ActionTool 工具描述只含不高于学生等级的动作
    std::string toolsJson = sm::agent::ActionTool::toolsJson(app, sm::Level::Student);
    CHECK(toolsJson.find("person.info") != std::string::npos);
    CHECK(toolsJson.find("admin.createUsers") == std::string::npos);

    // 越权：学生令牌直接调管理员动作应被拒（证明 agent 无特权）
    sm::Request req;
    req.action = "admin.listUsers";
    sm::Result res = app.dispatch(login.token, req);
    CHECK(!res.ok);
    CHECK(res.code == sm::Code::Denied);

    if (g_fail == 0) std::printf("ALL AGENT TESTS PASSED\n");
    else std::printf("%d AGENT TESTS FAILED\n", g_fail);
    return g_fail == 0 ? 0 : 1;
}
