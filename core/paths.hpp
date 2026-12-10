// paths.hpp — 运行时相对路径约定（均相对工作目录）。
#pragma once
#include <filesystem>
#include <string>

namespace sm::paths {

namespace fs = std::filesystem;

inline const std::string kData = "data";
inline const std::string kBackups = "backups";
inline const std::string kExports = "exports";

inline std::string userFile()   { return kData + "/user.txt"; }
inline std::string studentFile(){ return kData + "/student.txt"; }
inline std::string teacherFile(){ return kData + "/teacher.txt"; }
inline std::string scoreFile()  { return kData + "/score.txt"; }
inline std::string configFile() { return kData + "/config.txt"; }
inline std::string logFile()    { return kData + "/log.txt"; }

inline void ensureDirs() {
    std::error_code ec;
    fs::create_directories(kData, ec);
    fs::create_directories(kBackups, ec);
    fs::create_directories(kExports, ec);
}

}  // namespace sm::paths
