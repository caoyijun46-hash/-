// token.hpp — 无状态令牌：base64(id|level|expireAt|sig)。
#pragma once

#include <string>

#include "../contract.hpp"
#include "../model/model.hpp"
#include "../util/util.hpp"

namespace sm::token {

inline std::string sign(const std::string& key, const std::string& payload) {
    return util::fnvHex(key + "|" + payload);
}

inline std::string issue(const std::string& id, Level level, long long ttl, const std::string& key) {
    long long expireAt = util::nowSeconds() + ttl;
    std::string payload = id + "|" + std::to_string(static_cast<int>(level)) + "|" +
                          std::to_string(expireAt);
    std::string sig = sign(key, payload);
    return util::base64Encode(payload + "|" + sig);
}

// 返回是否解析成功；成功时填充 ctx（不含用户存在性/enabled 校验，那在网关做）。
inline bool verify(const std::string& token, const std::string& key, AuthCtx& ctx) {
    std::string raw;
    if (!util::base64Decode(token, raw)) return false;
    auto parts = util::split(raw, '|');
    if (parts.size() != 4) return false;
    const std::string& id = parts[0];
    int lv = 0;
    if (!util::parseInt(parts[1], lv)) return false;
    long long exp = 0;
    if (!util::parseLL(parts[2], exp)) return false;
    const std::string& sig = parts[3];
    std::string payload = id + "|" + parts[1] + "|" + parts[2];
    if (sign(key, payload) != sig) return false;
    if (util::nowSeconds() >= exp) return false;
    ctx.id = id;
    ctx.level = levelFromInt(lv);
    ctx.expireAt = exp;
    return true;
}

}  // namespace sm::token
