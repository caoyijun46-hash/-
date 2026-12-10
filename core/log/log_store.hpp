// log_store.hpp — 日志层：append 与本进程内的检索缓存。
#pragma once

#include <string>
#include <vector>

#include "../model/model.hpp"
#include "../parse/parse.hpp"
#include "../file/file_layer.hpp"

namespace sm {

class LogStore {
public:
    void setPath(const std::string& path) { path_ = path; }

    void append(const LogEntry& e) {
        file::appendLine(path_, parse::formatLog(e));
        cache_.push_back(e);
    }

    // 全量读取（用于查询/导出），以磁盘为准。
    std::vector<LogEntry> loadAll() const {
        std::vector<LogEntry> v;
        for (const auto& line : file::readLines(path_)) {
            LogEntry e;
            if (parse::parseLog(line, e)) v.push_back(e);
        }
        return v;
    }

    void clear() {
        file::writeLines(path_, {});
        cache_.clear();
    }

private:
    std::string path_ = "data/log.txt";
    std::vector<LogEntry> cache_;  // 本进程本次运行新增（目前查询仍以磁盘为准）
};

}  // namespace sm
