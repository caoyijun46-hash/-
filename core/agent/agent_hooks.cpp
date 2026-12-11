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

// 工具名必须匹配 ^[a-zA-Z0-9_-]+$（DeepSeek/OpenAI 约束），动作名含 '.'，故双向映射：'.' <-> '_'
static std::string toWireName(const std::string& action) {
    std::string s = action;
    for (char& c : s) if (c == '.') c = '_';
    return s;
}
static std::string fromWireName(const std::string& wire) {
    // 优先按注册表反查，避免误替换（动作名里没有 '_'，故直接可逆）
    std::string s = wire;
    for (char& c : s) if (c == '_') c = '.';
    return s;
}

std::string ActionTool::toWire(const std::string& action) { return toWireName(action); }
std::string ActionTool::fromWire(const std::string& wire) { return fromWireName(wire); }

// 已知参数的取值约束（作为 JSON Schema 的 description/enum），避免模型传非法值。
// 例：level 只接受 "1/2/3"，传 "student" 会被后端过滤成空结果。
static std::string paramExtra(const std::string& name) {
    if (name == "level")
        return ",\"enum\":[\"1\",\"2\",\"3\"],\"description\":\"1=学生,2=教师,3=管理员（仅数字）\"";
    if (name == "enabled")
        return ",\"enum\":[\"1\",\"0\"],\"description\":\"1=启用,0=停用\"";
    if (name == "gender")
        return ",\"enum\":[\"男\",\"女\"]";
    if (name == "order")
        return ",\"enum\":[\"desc\",\"asc\"],\"description\":\"desc=降序,asc=升序\"";
    if (name == "kind")
        return ",\"description\":\"scores=成绩单,ranking=排名表,info=学生信息,stats=统计报表\"";
    if (name == "course" || name == "subject")
        return ",\"description\":\"科目名，须与系统已有科目完全一致，如 语文\"";
    if (name == "limit")
        return ",\"description\":\"只取最近多少条日志（默认 2000，上限 10000）\"";
    return "";
}

// 把参数声明解析为 OpenAI function.parameters（JSON Schema）
static std::string paramsSchema(const std::vector<std::string>& params, std::string& requiredJson) {
    std::string props = "{";
    requiredJson = "[";
    bool firstReq = true;
    bool firstProp = true;
    for (const auto& raw : params) {
        std::string name = raw;
        bool optional = false;
        if (!name.empty() && name.back() == '?') { optional = true; name.pop_back(); }
        // 跳过复合占位（如 "r{i}.*"、"科目=分数..."），不作为独立参数
        if (name.find('{') != std::string::npos || name.find('=') != std::string::npos) continue;
        if (!firstProp) props += ",";
        firstProp = false;
        props += "\"" + jsonEscape(name) + "\":{\"type\":\"string\"" + paramExtra(name) + "}";
        if (!optional) {
            if (!firstReq) requiredJson += ",";
            firstReq = false;
            requiredJson += "\"" + jsonEscape(name) + "\"";
        }
    }
    requiredJson += "]";
    props += "}";
    return "{\"type\":\"object\",\"properties\":" + props + ",\"required\":" + requiredJson + "}";
}

std::string ActionTool::toolsJson(const App& app, Level who) {
    std::string o = "[";
    bool first = true;
    for (const auto& s : app.actions()) {
        if (static_cast<int>(s.level) > static_cast<int>(who)) continue;
        if (s.action == "system.actions") continue;
        std::string reqJson;
        std::string schema = paramsSchema(s.params, reqJson);
        if (!first) o += ",";
        first = false;
        o += "{\"type\":\"function\",\"function\":{\"name\":\"" + jsonEscape(toWireName(s.action)) +
             "\",\"description\":\"" + jsonEscape(s.action + " - " + s.desc) +
             "\",\"parameters\":" + schema + "}}";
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

std::string ActionTool::invoke(App& app, const std::string& token, const ToolCall& call,
                               std::string* wireNameOut, std::string* callIdOut) {
    std::string action = fromWireName(call.name);
    if (wireNameOut) *wireNameOut = call.name;
    if (callIdOut) *callIdOut = call.id;
    Request req;
    req.action = action;
    req.params = call.args;
    Result r = app.dispatch(token, req);
    std::string out = std::string(r.ok ? "OK" : codeName(r.code));
    if (!r.msg.empty()) out += ": " + r.msg;
    if (!r.data.empty()) out += "\n" + tableToText(r.data);
    return out;
}

}  // namespace sm::agent
