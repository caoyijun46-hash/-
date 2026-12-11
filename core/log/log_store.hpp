// log_store.hpp — 日志层：append 与本进程内的检索缓存。
#pragma once

#include <algorithm>
#include <fstream>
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

    // 只读文件末尾 maxLines 行（用于日志过长时限制读取量），不整文件读入。
    std::vector<LogEntry> loadTail(int maxLines) const {
        std::vector<LogEntry> v;
        if (maxLines <= 0) return v;
        std::ifstream in(path_, std::ios::binary);
        if (!in) return v;
        in.seekg(0, std::ios::end);
        std::streamoff size = in.tellg();
        if (size <= 0) return v;
        const std::streamoff chunk = 256 * 1024;
        std::string buf;
        std::streamoff pos = size;
        while (pos > 0 && std::count(buf.begin(), buf.end(), '\n') <= maxLines) {
            std::streamoff step = pos < chunk ? pos : chunk;
            pos -= step;
            in.seekg(pos);
            std::string part(static_cast<size_t>(step), '\0');
            in.read(&part[0], step);
            buf = part + buf;
        }
        std::vector<std::string> lines;
        std::string cur;
        for (char ch : buf) {
            if (ch == '\n') { if (!cur.empty() && cur.back() == '\r') cur.pop_back(); lines.push_back(cur); cur.clear(); }
            else cur.push_back(ch);
        }
        if (!cur.empty()) { if (cur.back() == '\r') cur.pop_back(); lines.push_back(cur); }
        if (pos > 0 && !lines.empty()) lines.erase(lines.begin());  // 首行可能被截断，丢弃
        size_t start = lines.size() > static_cast<size_t>(maxLines) ? lines.size() - static_cast<size_t>(maxLines) : 0;
        for (size_t i = start; i < lines.size(); ++i) {
            LogEntry e;
            if (parse::parseLog(lines[i], e)) v.push_back(e);
        }
        return v;
    }

    // 全量读取（用于导出），以磁盘为准。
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
