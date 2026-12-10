#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

#include <sstream>
#include <string>

#include "http_llm_client.hpp"

namespace sm::agent {

namespace {

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
    return w;
}

std::string jsonEsc(const std::string& s) {
    std::string o;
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


bool postJson(const std::string& url, const std::string& apiKey, const std::string& body,
              std::string& out, std::string& err) {
    // 解析 https://host/path
    std::wstring wurl = utf8ToWide(url);
    bool https = wurl.rfind(L"https://", 0) == 0;
    std::wstring rest = wurl.substr(https ? 8 : 7);
    auto slash = rest.find(L'/');
    std::wstring host = slash == std::wstring::npos ? rest : rest.substr(0, slash);
    std::wstring path = slash == std::wstring::npos ? L"/" : rest.substr(slash);

    HINTERNET hSession = WinHttpOpen(L"SM-Agent/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) { err = "WinHttpOpen 失败"; return false; }
    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(),
                                        https ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); err = "WinHttpConnect 失败"; return false; }
    DWORD flags = https ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", path.c_str(), nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); err = "WinHttpOpenRequest 失败"; return false; }

    std::wstring headers = L"Content-Type: application/json\r\n";
    if (!apiKey.empty()) headers += L"Authorization: Bearer " + utf8ToWide(apiKey) + L"\r\n";

    BOOL ok = WinHttpSendRequest(hRequest, headers.c_str(), (DWORD)-1L,
                                 (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0);
    if (ok) ok = WinHttpReceiveResponse(hRequest, nullptr);

    if (!ok) {
        err = "HTTP 请求失败，错误码 " + std::to_string(GetLastError());
        WinHttpCloseHandle(hRequest); WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession);
        return false;
    }
    DWORD status = 0, sz = sizeof(status);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
    std::string resp;
    DWORD avail = 0;
    do {
        if (!WinHttpQueryDataAvailable(hRequest, &avail)) break;
        if (avail == 0) break;
        std::string buf(avail, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(hRequest, buf.data(), avail, &read)) break;
        resp.append(buf.data(), read);
    } while (avail > 0);

    WinHttpCloseHandle(hRequest); WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession);
    if (status < 200 || status >= 300) {
        err = "HTTP " + std::to_string(status) + ": " + resp.substr(0, 300);
        return false;
    }
    out = resp;
    return true;
}

}  // namespace

std::string HttpLlmClient::buildRequestBody(const std::vector<ChatMessage>& history,
                                            const std::string& toolsJson) const {
    std::ostringstream o;
    o << "{\"model\":\"" << jsonEsc(model_) << "\",\"messages\":[";
    bool first = true;
    for (const auto& m : history) {
        if (!first) o << ",";
        first = false;
        if (m.role == "tool") {
            o << "{\"role\":\"tool\",\"tool_call_id\":\"" << jsonEsc(m.toolCallId)
              << "\",\"content\":\"" << jsonEsc(m.content) << "\"}";
        } else if (m.role == "assistant" && !m.toolCallsJson.empty()) {
            // 回放带工具调用的助手消息
            o << "{\"role\":\"assistant\",\"content\":\"" << jsonEsc(m.content)
              << "\",\"tool_calls\":" << m.toolCallsJson << "}";
        } else {
            o << "{\"role\":\"" << jsonEsc(m.role) << "\",\"content\":\"" << jsonEsc(m.content) << "\"}";
        }
    }
    o << "]";
    if (!toolsJson.empty() && toolsJson != "[]") o << ",\"tools\":" << toolsJson;
    o << "}";
    return o.str();
}

namespace {

// 从 pos 开始找到与之配对的右括号（处理字符串与转义）
size_t matchBracket(const std::string& s, size_t openPos) {
    char open = s[openPos];
    char close = (open == '[') ? ']' : '}';
    int depth = 0;
    bool inStr = false;
    for (size_t i = openPos; i < s.size(); ++i) {
        char c = s[i];
        if (inStr) {
            if (c == 0x5C) ++i;
            else if (c == '"') inStr = false;
            continue;
        }
        if (c == '"') inStr = true;
        else if (c == open) ++depth;
        else if (c == close) { --depth; if (depth == 0) return i; }
    }
    return std::string::npos;
}

// 在 JSON 对象串中取字符串字段
bool fieldStr(const std::string& obj, const std::string& key, std::string& out) {
    std::string pat = "\"" + key + "\"";
    auto p = obj.find(pat);
    if (p == std::string::npos) return false;
    p = obj.find(':', p);
    if (p == std::string::npos) return false;
    p = obj.find('"', p);
    if (p == std::string::npos) return false;
    std::string v;
    for (size_t i = p + 1; i < obj.size(); ++i) {
        char c = obj[i];
        if (c == 0x5C && i + 1 < obj.size()) {
            char n = obj[++i];
            if (n == 'n') v += '\n';
            else if (n == 'r') v += '\r';
            else if (n == 't') v += '\t';
            else v += n;
            continue;
        }
        if (c == '"') { out = v; return true; }
        v.push_back(c);
    }
    return false;
}

// 解析 arguments（JSON 对象串）为 key->value（值统一转字符串）
std::unordered_map<std::string, std::string> parseArgs(const std::string& args) {
    std::unordered_map<std::string, std::string> m;
    size_t i = 0;
    while (i < args.size()) {
        auto q1 = args.find('"', i);
        if (q1 == std::string::npos) break;
        auto q2 = args.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        std::string key = args.substr(q1 + 1, q2 - q1 - 1);
        auto colon = args.find(':', q2);
        if (colon == std::string::npos) break;
        // 定位值
        size_t v = colon + 1;
        while (v < args.size() && (args[v] == ' ' || args[v] == '\n' || args[v] == '\t' || args[v] == '\r')) ++v;
        std::string val;
        if (v < args.size() && args[v] == '"') {
            std::string tmp;
            size_t j = v + 1;
            for (; j < args.size(); ++j) {
                char c = args[j];
                if (c == 0x5C && j + 1 < args.size()) { tmp.push_back(args[++j]); continue; }
                if (c == '"') break;
                tmp.push_back(c);
            }
            val = tmp;
            i = (j < args.size()) ? j + 1 : j;
        } else {
            size_t j = v;
            while (j < args.size() && args[j] != ',' && args[j] != '}') ++j;
            val = args.substr(v, j - v);
            // 去空白
            while (!val.empty() && (val.back() == ' ' || val.back() == '\n' || val.back() == '\r')) val.pop_back();
            i = j;
        }
        m[key] = val;
    }
    return m;
}

}  // namespace

ChatResponse parseOpenAiResponse(const std::string& body) {
    ChatResponse r;
    // 定位 message 对象
    auto mp = body.find("\"message\"");
    if (mp == std::string::npos) {
        // 可能是错误对象
        std::string err;
        if (fieldStr(body, "message", err)) r.assistantText = "（接口错误）" + err;
        return r;
    }
    auto objOpen = body.find('{', mp);
    if (objOpen == std::string::npos) return r;
    size_t objClose = matchBracket(body, objOpen);
    if (objClose == std::string::npos) objClose = body.size();
    std::string msg = body.substr(objOpen, objClose - objOpen + 1);

    // content（可能为空字符串）
    fieldStr(msg, "content", r.assistantText);

    // tool_calls 数组
    auto tp = msg.find("\"tool_calls\"");
    if (tp != std::string::npos) {
        auto arrOpen = msg.find('[', tp);
        if (arrOpen != std::string::npos) {
            size_t arrClose = matchBracket(msg, arrOpen);
            std::string arr = msg.substr(arrOpen, arrClose == std::string::npos ? std::string::npos
                                                                               : arrClose - arrOpen + 1);
            size_t pos = 0;
            while (true) {
                auto fnp = arr.find("\"function\"", pos);
                if (fnp == std::string::npos) break;
                auto fo = arr.find('{', fnp);
                if (fo == std::string::npos) break;
                size_t fc = matchBracket(arr, fo);
                std::string fnObj = arr.substr(fo, fc == std::string::npos ? std::string::npos : fc - fo + 1);
                ToolCall call;
                fieldStr(fnObj, "name", call.name);
                std::string argsStr;
                if (fieldStr(fnObj, "arguments", argsStr)) call.args = parseArgs(argsStr);
                // tool_call id 位于 "function" 之前的外层对象里
                {
                    auto idp = arr.rfind("\"id\"", fnp);
                    if (idp != std::string::npos) {
                        auto c = arr.find(':', idp);
                        auto q1 = arr.find('"', c);
                        if (c != std::string::npos && q1 != std::string::npos) {
                            auto q2 = arr.find('"', q1 + 1);
                            if (q2 != std::string::npos) call.id = arr.substr(q1 + 1, q2 - q1 - 1);
                        }
                    }
                }
                r.toolCalls.push_back(call);
                pos = (fc == std::string::npos) ? arr.size() : fc + 1;
            }
        }
    }
    if (!r.toolCalls.empty()) r.assistantToolCallsJson =
        [&]() {
            auto tp2 = msg.find("\"tool_calls\"");
            auto arrOpen = msg.find('[', tp2);
            size_t arrClose = matchBracket(msg, arrOpen);
            return msg.substr(arrOpen, arrClose == std::string::npos ? std::string::npos
                                                                     : arrClose - arrOpen + 1);
        }();
    return r;
}

ChatResponse HttpLlmClient::parseResponse(const std::string& body) const {
    return parseOpenAiResponse(body);
}

ChatResponse HttpLlmClient::chat(const std::vector<ChatMessage>& history,
                                 const std::string& toolsJson) {
    ChatResponse out;
    if (endpoint_.empty()) { out.assistantText = "（未配置接口地址）"; return out; }
    std::string body = buildRequestBody(history, toolsJson);
    std::string resp, err;
    if (!postJson(endpoint_, apiKey_, body, resp, err)) {
        out.assistantText = "语言模型请求失败：" + err;
        return out;
    }
    return parseResponse(resp);
}

}  // namespace sm::agent
