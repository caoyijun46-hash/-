// agent_hooks.cpp — ActionTool 实现：把动作注册表暴露为 LLM 工具并调用 dispatch。
#include "agent_hooks.hpp"
#include "../app.hpp"
#include "../util/util.hpp"

namespace sm::agent {

static std::string jsonEscape(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default: o.push_back(c);
        }
    }
    return o;
}

std::string ActionTool::toolsJson(const App& app, Level who) {
    std::string o = "[";
    bool first = true;
    for (const auto& s : app.actions()) {
        if (static_cast<int>(s.level) > static_cast<int>(who)) continue;
        if (s.action == "system.actions") continue;
        if (!first) o += ",";
        first = false;
        o += "{\"name\":\"" + jsonEscape(s.action) + "\",\"description\":\"" +
             jsonEscape(s.desc) + "\",\"params\":[";
        for (size_t i = 0; i < s.params.size(); ++i) {
            if (i) o += ",";
            o += "\"" + jsonEscape(s.params[i]) + "\"";
        }
        o += "]}";
    }
    o += "]";
    return o;
}

static std::string tableToText(const Table& t) {
    std::string o;
    for (const auto& row : t) {
        o += util::join(row, " | ");
        o += "\n";
    }
    return o;
}

std::string ActionTool::invoke(App& app, const std::string& token, const ToolCall& call) {
    Request req;
    req.action = call.name;
    req.params = call.args;
    Result r = app.dispatch(token, req);
    std::string out = std::string(r.ok ? "OK" : codeName(r.code));
    if (!r.msg.empty()) out += ": " + r.msg;
    if (!r.data.empty()) out += "\n" + tableToText(r.data);
    return out;
}

}  // namespace sm::agent
