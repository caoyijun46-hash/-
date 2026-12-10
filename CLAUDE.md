# 学生成绩管理系统（C++ / Dear ImGui）

> **继续未完成工作前必读：`tests/HANDOFF.md`**（当前进度、真机测试配方、待测清单）。上下文压缩后从这里恢复。

## 项目定位

面向对象程序设计课程实践项目。三类用户（学生 / 教师 / 超级管理员）的学生成绩管理系统。
纯 C++17 实现，无数据库，数据存于 `data/` 下的文本文件。图形界面使用 Dear ImGui。

架构与业务规则在 `docs/DESIGN.md` 中固化，**改设计先改文档再改代码**。

## 目录结构（分层，不得跨层反向依赖）

```
学生成绩管理系统改/
├── CLAUDE.md                  # 本文件：项目约定
├── build.bat                  # GUI 构建入口
├── docs/
│   ├── DESIGN.md              # 架构与业务规则（唯一事实源）
│   └── AGENT.md               # agent 接入说明
├── core/                      # 纯逻辑后端，零 ImGui、零 printf、零 cin
│   ├── contract.hpp           # Request / Result / Table / ActionSpec / Level / Code
│   ├── model/                 # 数据模型（User / Person / Student / Teacher / Score / Settings / LogEntry）
│   ├── file/                  # 文件层：按行读、整写、追加
│   ├── parse/                 # 解析层：行 <-> 模型
│   ├── repo/                  # 仓储层：以 id 为索引的内存表 + 落盘
│   ├── biz/                   # 业务层：Session / Profile / Student / Teacher / Admin
│   ├── log/                   # 日志层
│   ├── gateway/               # 网关层：令牌解析、动作注册、分发
│   └── app.hpp/.cpp           # 门面：login / dispatch，持有全部状态
├── data/                      # 运行时数据（txt）
├── backups/                   # 备份（运行时生成）
├── exports/                   # 导出（运行时生成）
├── tests/                     # 测试程序
├── agent/                     # agent 客户端（命令行，调 dispatch）
└── gui/                       # Dear ImGui 前端（只调 App，不碰 core 内部）
```

## 分层铁律

1. `core/` **不得**出现 ImGui、`printf`、`std::cout`、`std::cin`、弹窗或任何 UI 交互。
2. 前端（`gui/`、`agent/`、测试）只 include `core/contract.hpp`、`core/app.hpp`，**不得**直接 include repo/parse/file 内部头。
3. 业务真相（排名、绩点、统计、权限、及格线）只在 `core/` 实现一次；前端只做渲染、本地排序、分页、格式化。
4. 错误文案由后端 `Result.msg` 给出；前端只显示，不自造文案。
5. 破坏性批量操作（删账号、删科目、钳分、清日志、恢复备份）由前端弹高危确认框，后端一次执行。
6. 密钥、密码不写入日志。

## 命名与代码约定

- 文件 snake_case；类型 PascalCase；函数 camelCase；成员变量尾下划线。
- 除 `third_party/` 外不引入第三方库；仅用系统 g++ 与 OpenGL（GUI）。
- 编译零警告（`-Wall -Wextra`）。
- 文本数据统一 UTF-8；文件字段分隔符 `|`；科目名不得含 `| : , ; =`。

## 构建与验证

- 后端自测：`build_tests.bat`（编译并运行全部测试，零警告）
- GUI：`build.bat` → `bin/score_manager.exe`
- Agent：`agent/build_agent.bat` → `bin/agent.exe`
- 数据文件位于 `data/`，首次运行前已随仓库提供初始种子数据。

## 清理规则

- `bin/` 构建产物可随时删除；`backups/`、`exports/` 运行时生成。
- 不提交 `bin/`、`.tmp/`。
