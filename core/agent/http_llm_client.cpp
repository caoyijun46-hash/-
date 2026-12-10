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

// 极简 JSON 取值（够用于固定响应结构）
bool extractStr(const std::string& j, const std::string& key, std::string& out) {
    std::string pat = "\"" + key + "\"";
    auto p = j.find(pat);
    if (p == std::string::npos) return false;
    p = j.find(':', p);
    if (p == std::string::npos) return false;
    p = j.find('"', p);
    if (p == std::string::npos) return false;
    std::string v;
    for (size_t i = p + 1; i < j.size(); ++i) {
        char c = j[i];
        if (c == '\\' && i + 1 < j.size()) {
            char n = j[++i];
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
        std::string role = m.role;
        if (role == "tool") role = "tool";
        o << "{\"role\":\"" << jsonEsc(role) << "\",\"content\":\"" << jsonEsc(m.content) << "\"";
        if (role == "tool" && !m.toolName.empty())
            o << ",\"name\":\"" << jsonEsc(m.toolName) << "\"";
        o << "}";
    }
    o << "]";
    // 以“函数调用约定”附加工具说明，便于任何兼容接口解析
    o << ",\"tools\":" << (toolsJson.empty() ? "[]" : toolsJson);
    o << "}";
    return o.str();
}

ChatResponse HttpLlmClient::parseResponse(const std::string& body) const {
    ChatResponse r;
    // 兼容两种返回：choices[0].message.content / choices[0].message.tool_calls
    extractStr(body, "content", r.assistantText);
    // 简化：若含 tool_calls 段，解析 name 与参数（数组内逐个 "name"/"arguments"）
    auto tc = body.find("tool_calls");
    if (tc != std::string::npos) {
        size_t pos = tc;
        while (true) {
            auto np = body.find("\"name\"", pos);
            if (np == std::string::npos) break;
            std::string name;
            if (!extractStr(body.substr(np), "name", name)) break;
            ToolCall call;
            call.name = name;
            auto ap = body.find("\"arguments\"", np);
            std::string argsRaw;
            if (ap != std::string::npos && extractStr(body.substr(ap), "arguments", argsRaw)) {
                // arguments 是 JSON 字符串：{"subject":"语文"}
                auto k = argsRaw.find("\"");
                if (k != std::string::npos) {
                    size_t i = k;
                    while (i < argsRaw.size()) {
                        auto q1 = argsRaw.find('"', i);
                        if (q1 == std::string::npos) break;
                        auto q2 = argsRaw.find('"', q1 + 1);
                        if (q2 == std::string::npos) break;
                        std::string key = argsRaw.substr(q1 + 1, q2 - q1 - 1);
                        auto colon = argsRaw.find(':', q2);
                        if (colon == std::string::npos) break;
                        auto v1 = argsRaw.find('"', colon);
                        std::string val;
                        if (v1 != std::string::npos) {
                            auto v2 = argsRaw.find('"', v1 + 1);
                            if (v2 != std::string::npos) val = argsRaw.substr(v1 + 1, v2 - v1 - 1);
                        }
                        call.args[key] = val;
                        i = q2 + 1;
                    }
                }
            }
            r.toolCalls.push_back(call);
            pos = np + 1;
        }
    }
    return r;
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
