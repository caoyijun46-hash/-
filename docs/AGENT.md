# 内置自然语言助手（Agent）接入说明

> 助手 **内置在 GUI 里**（主界面右上「自然语言助手」面板），不是外部独立 agent 进程。
> 它通过 **一个可插拔的 LLM 对话接口** 与语言模型通信，接口由外部提供。

## 1. 分层

```
gui/main.cpp（UI 面板 ui_assistant.hpp）
        │  用户输入自然语言
        ▼
core/agent/assistant.{hpp,cpp}      Assistant：维护对话历史、跑工具调用循环（≤6 轮）
        │  请求：messages + toolsJson
        ▼
core/agent/agent_hooks.hpp          LlmClient 抽象（外部实现）
        │
        ▼
core/agent/http_llm_client.{hpp,cpp}  OpenAI 兼容 HTTP 实现（WinHTTP）
        │  工具调用结果
        ▼
core/agent/agent_hooks.cpp           ActionTool::invoke → App::dispatch(token, ...)
```

**关键点：助手没有任何特权。** 它只能调用 `system.actions` 里不高于当前登录等级的动作，
且走的是同一个 `App::dispatch`，权限判定与手动点击完全一致。

## 2. 配置（外部提供）

在 `data/agent.ini` 写入：

```ini
endpoint=https://<你的服务地址>/v1/chat/completions
key=<你的密钥>
model=<模型名>
```

- 未配置 `endpoint` 时，助手下方面板提示「未配置语言模型接口」，其余功能不受影响。
- key 只用于请求头，不写入日志（遵守项目规则）。

## 3. 接口契约（LlmClient）

```cpp
struct ChatMessage { std::string role;      // "system" | "user" | "assistant" | "tool"
                     std::string content;
                     std::string toolName; };

struct ToolCall { std::string name;
                  std::unordered_map<std::string,std::string> args; };

struct ChatResponse { std::string assistantText;          // 给用户看的回复
                      std::vector<ToolCall> toolCalls; }; // 需要执行的动作

class LlmClient {
    virtual ChatResponse chat(const std::vector<ChatMessage>& history,
                              const std::string& toolsJson) = 0;
};
```

- `toolsJson` = `[{"name":"teacher.setScore","description":"...","params":["id","subject","value"]}, ...]`
- 要接入别的协议（Anthropic、自有 HTTP、本地模型），**只需再实现一个 `LlmClient`**，
  UI 与业务不动。

## 4. 注册自定义实现

`gui/main.cpp` 的 `UiState::enterAs` 中按配置构造：

```cpp
if (!ep.empty()) cli = std::make_unique<sm::agent::HttpLlmClient>(ep, key, model);
// 换成自己的实现：std::make_unique<MyLlmClient>(...);
```

## 5. 已验证

`tests/agent_mock_test.cpp` 用脚本化的 Mock LlmClient 验证了完整工具循环
（自然语言 → 工具调用 → dispatch → 结果回填 → 最终回答），无需网络。
构建：`build_tests.bat`。

## 6. 当前已部署的代理（本课程环境）

服务器（阿里云轻量，IP 见 `data/agent.ini` 的 endpoint，不入库）上跑一个极简 OpenAI 兼容代理（systemd 服务 `llm_proxy`，
脚本 `/opt/llm_proxy.py`，环境变量 `/etc/llm_proxy.env`），转发到 DeepSeek。客户端侧在
`data/agent.ini` 配置（该文件已被 .gitignore 排除，密钥不入库）：

```ini
endpoint=http://<服务器IP>/v1/chat/completions
key=<代理鉴权密钥>
model=deepseek-chat
```

- 代理用 `Authorization: Bearer <代理鉴权密钥>` 做本地鉴权，再换成服务器上的 DeepSeek key 转发。
  该密钥只校验本地请求，真实 DeepSeek key 只存于服务器 `/etc/llm_proxy.env`，不下发到客户端。
- 工具名映射：DeepSeek 要求函数名匹配 `^[a-zA-Z0-9_-]+$`，而动作名含 `.`，故客户端把
  `teacher.setScore` ↔ `teacher_setScore`（`.` ↔ `_`）双向映射，模型看到的是下划线名。
- 已实测：模型能自主调用工具、拿回数据、组织中文回答。
- 恢复原 80 端口服务（gobang）：`docker start gobang`。
