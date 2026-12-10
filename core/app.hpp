// app.hpp — 门面：装载数据、login、dispatch、动作注册表。前端唯一入口。
#pragma once

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "contract.hpp"
#include "model/model.hpp"
#include "repo/repos.hpp"
#include "log/log_store.hpp"
#include "token/token.hpp"
#include "util/util.hpp"
#include "biz/common.hpp"
#include "biz/services.hpp"
#include "biz/teacher_service.hpp"
#include "biz/admin_service.hpp"
#include "paths.hpp"

namespace sm {

class App {
public:
    App();

    bool loadAll() {
        paths::ensureDirs();
        users_.load(paths::userFile());
        students_.load(paths::studentFile());
        teachers_.load(paths::teacherFile());
        scores_.load(paths::scoreFile());
        settings_.load(paths::configFile());
        logs_.setPath(paths::logFile());

        // 启动校验：管理员恰好一条
        int adminCount = 0;
        for (const auto& u : users_.all())
            if (u.level == Level::Admin) ++adminCount;
        return adminCount == 1;
    }

    // ---- 登录 ----
    AuthResult login(const std::string& id, const std::string& pwd) {
        biz::SessionService s(ctx_);
        biz::Outcome o = s.login(id, pwd);
        // 登录日志
        LogEntry e;
        e.time = util::nowString();
        e.actorId = id;
        const User* u = users_.get(id);
        e.level = u ? u->level : Level::Student;
        e.funcName = "auth.login";
        e.ok = o.res.ok;
        e.detail = o.detail;
        logs_.append(e);

        AuthResult r;
        r.ok = o.res.ok;
        r.code = o.res.code;
        r.msg = o.res.msg;
        if (o.res.ok) r.token = s.takeToken();
        return r;
    }

    // ---- 统一分发 ----
    Result dispatch(const std::string& token, const Request& req, bool recordLog = true) {
        // 网关层拒绝也要留痕：成功与失败都记日志（与 DESIGN 第 5/7 节一致）。
        auto reject = [&](Code code, const std::string& msg, const std::string& actor,
                          Level lv) -> Result {
            LogEntry e;
            e.time = util::nowString();
            e.actorId = actor;
            e.level = lv;
            e.funcName = req.action.empty() ? "-" : req.action;
            e.ok = false;
            e.detail = "gateway: " + msg;
            if (recordLog) logs_.append(e);
            return Result::make(code, msg);
        };

        AuthCtx who;
        if (!token::verify(token, settings_.get().key, who)) {
            return reject(Code::Denied, "令牌无效或已过期，请重新登录", "?", Level::Student);
        }
        const User* u = users_.get(who.id);
        if (!u) return reject(Code::Denied, "账号不存在，请重新登录", who.id, who.level);
        if (!u->enabled) return reject(Code::Denied, "账号已被禁用", who.id, who.level);
        if (static_cast<int>(u->level) > static_cast<int>(who.level)) {
            return reject(Code::Denied, "令牌权限异常", who.id, who.level);
        }

        auto it = routes_.find(req.action);
        if (it == routes_.end())
            return reject(Code::Invalid, "未知操作: " + req.action, who.id, who.level);
        const Route& route = it->second;
        if (static_cast<int>(who.level) < static_cast<int>(route.spec.level)) {
            return reject(Code::Denied, "权限不足", who.id, who.level);
        }

        biz::Outcome o;
        if (req.action == "system.actions") {
            Table t = makeTable({"action", "desc", "params"});
            for (const auto& s : specs_) {
                if (static_cast<int>(s.level) > static_cast<int>(who.level)) continue;
                addRow(t, {s.action, s.desc, util::join(s.params, ",")});
            }
            o = biz::okOut("", std::move(t), "");
        } else {
            o = route.handler(who, req);
        }

        // 统一写日志（成功与失败都记）
        LogEntry e;
        e.time = util::nowString();
        e.actorId = who.id;
        e.level = who.level;
        e.funcName = req.action;
        e.ok = o.res.ok;
        e.detail = o.detail;
        if (recordLog) logs_.append(e);
        return o.res;
    }

    // 当前令牌对应的上下文（供前端展示“我是谁”，不用于业务）
    bool peek(const std::string& token, AuthCtx& out) const {
        return token::verify(token, settings_.get().key, out);
    }

    // 所有动作（供 system.actions / 前端菜单）
    const std::vector<ActionSpec>& actions() const { return specs_; }

    SettingsRepo& settings() { return settings_; }

private:
    using Handler = std::function<biz::Outcome(const AuthCtx&, const Request&)>;
    struct Route { ActionSpec spec; Handler handler; };

    void reg(std::string action, Level level, std::string desc, std::vector<std::string> params,
             Handler h) {
        specs_.push_back({action, level, desc, params});
        routes_[action] = Route{specs_.back(), std::move(h)};
        // system.actions 单独在 dispatch 里处理
    }

    void buildRoutes();

    UserRepo users_;
    StudentRepo students_;
    TeacherRepo teachers_;
    ScoreRepo scores_;
    SettingsRepo settings_;
    LogStore logs_;
    biz::ServiceContext ctx_;
    std::vector<ActionSpec> specs_;
    std::unordered_map<std::string, Route> routes_;
};

inline App::App() : ctx_{users_, students_, teachers_, scores_, settings_, logs_, nullptr} {
    ctx_.reloadFromDisk = [this]() {
        loadAll();
        return Result::makeOk();
    };
    buildRoutes();
}

}  // namespace sm
#include "app_routes.hpp"
