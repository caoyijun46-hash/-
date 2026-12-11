# 代码导读（READING）— 把项目从黑盒变白盒

> 读法：不要从头到尾通读。先追一条请求的完整旅程（第 1 节），再用测试当地图（第 2 节），
> 需要查某个文件时用第 3 节的职责表。第 4 节是练习，第 5 节是答辩高频问题。

---

## 1. 追一条请求的完整旅程

以**教师录成绩**（`teacher.setScore`）为例。同类业务请求全部长这个样，追通这一条就等于追通了全部。

```
gui/ui_teacher.hpp            教师在成绩录入页点"保存"
    │                         前端只组装请求：Request{action, params}，
    │                         不算排名、不算绩点、不自造文案（分层铁律 2/3/4）。
    ▼
core/app.hpp  App::dispatch(token, req)
    │                         网关层，所有请求的唯一入口，做四件事：
    │                         ① token::verify 验令牌（app.hpp:83）
    │                         ② 查 users_ 表确认账号存在且启用（:86-88）
    │                         ③ 比对令牌级别 vs 动作所需级别（:97）
    │                         ④ 无论成败都写一条日志（:113-121）
    ▼
core/app_routes.hpp:58        路由表：reg("teacher.setScore", Level::Teacher, ...,
    │                         [T](auto& w, auto& r){ return s.setScore(w, r); })
    │                         全部 41 个动作的"动作名 → 业务函数"映射都在这一个文件，
    │                         查"系统有哪些功能"就看它。
    ▼
core/biz/teacher_service.hpp  Outcome setScore(who, req)（:66）
    │                         业务校验按失败顺序排列：
    │                         缺参 → 分数格式 → studentAccess（是否本班学生）
    │                         → 科目存在 → 分数区间 → 通过后才写数据。
    │                         返回 Outcome = 对外 Result + 写日志用的 detail。
    ▼
core/biz/common.hpp:92        studentAccess()：权限判断只在这里实现一次
    │                         （管理员任意 / 学生仅本人 / 教师限所带班级）。
    ▼
core/repo/repos.hpp           ScoreRepo：以 id 为索引的内存表；
    │                         sc.find(subj) 有则改、无则 push，然后 save() 落盘。
    ▼
core/file/file_layer.hpp      writeLines()：整文件重写 data/score.txt（| 分隔，UTF-8）。
```

**改分数为什么这样走**：每一层只做一类事——文件层只管 IO 字节，仓储层管"按 id 找、改、存"，
业务层管规则（权限/区间），路由层管"谁有资格调它"，网关管"你是不是你"。任何一层被替换
（比如以后换数据库），其他层不用动。

**另一条值得追的旅程**：登录。`gui/main.cpp` 登录框 → `App::login`（app.hpp:44 附近）→
`SessionService.login` → `token::issue`（core/token/token.hpp:16）。令牌是
`base64(id|level|expireAt|sig)`，`sig = fnvHash(key|payload)`——无状态，服务器不存会话，
所以重启进程不挤掉已登录用户；代价是改 key 才能作废全部令牌（`admin.setKey` 就是干这个的）。

---

## 2. 把测试当地图

`tests/backend_test.cpp`（约 2000 行）不是"测试"，是**可执行的需求文档**：
36 个用例名 = 36 个功能点，每个用例里的 CHECK 就是该功能对外的全部行为契约。

用法：

```bash
cmd.exe //c "C:\Users\caoyi\Desktop\面向对象\学生成绩管理系统改\build_tests.bat"
```

- 想搞懂某个功能 → 找同名 case（caseAdminRoster、caseAdminBackupRestore…），
  看它断言了什么。
- 想知道"改 X 会影响什么" → 做**红笔实验**：把 `core/biz/stats.hpp:17` 的
  `subjectPoint` 里及格线 `60.0` 改成 `65.0`，跑测试。所有变红的断言，
  就是这次改动的全部波及面（绩点、排名、统计、报表都会红）。改回来。
- 测试自己搭沙盒：`resetSandbox()`（backend_test.cpp:136）在临时目录写一套种子数据
  （A001 管理员、T001-3 教师、S001-5 学生、S900/T900 禁用账号），每个用例从零开始，
  互不污染，也不碰真实 `data/`。

当前基线：**36 用例 / 630 断言，全绿**。任何改动之后跑一次，红了先看断言消息再改代码。

---

## 3. 文件职责表（按层，数字是行数）

```
core/                       纯逻辑后端。零 ImGui、零 printf、零 cin（分层铁律 1）。
├── contract.hpp      101   Request / Result / Table / Level / Code —— 前后端唯一契约
├── app.hpp           168   App 门面：login + dispatch + 路由注册；持有全部仓库
├── app_routes.hpp    166   41 个动作的注册表（动作名/所需级别/参数说明/业务函数）
├── paths.hpp          28   data/、backups/、exports/ 路径集中在这里
├── model/model.hpp    97   User / Person / Student / Teacher / Score / Subject / LogEntry
├── parse/parse.hpp   170   行文本 ↔ 模型（| 分隔字段的双向解析）
├── file/file_layer.hpp 38  readLines / writeLines / appendLine —— 只有这层碰文件
├── repo/repos.hpp    199   以 id 为索引的内存表 + save() 落盘
├── log/log_store.hpp  80   追加写日志；loadTail 只倒读文件尾部（防日志过大卡顿）
├── token/token.hpp    45   无状态令牌的签发与校验（base64(id|level|expireAt|sig)）
├── biz/                     业务层：规则只写一次
│   ├── common.hpp    158   ServiceContext、studentAccess（权限）、scoreTable
│   ├── stats.hpp     150   绩点/排名/聚合/分布 —— 全系统唯一的业务真相
│   ├── services.hpp  208   会话/个人信息/成绩查看/学情/分布
│   ├── teacher_service.hpp 273  教师全部业务（学生管理/录分/排名/导入导出）
│   ├── admin_service.hpp    763  管理员全部业务（账号/全量数据/科目/日志/备份恢复）
│   ├── import.hpp    140   教师 CSV 导入（先校验后写入，拒绝部分提交）
│   └── export/export_layer.hpp 45  导出文件到 exports/
└── agent/                   内置语言助手：LlmClient 抽象、工具 schema 生成、HTTP 调用

gui/                        前端，只 include contract.hpp 和 app.hpp
├── main.cpp          464   窗口/渲染循环/登录/菜单/改密弹窗
├── ui_common.hpp     317   ResultView、renderTable、formInput、Toast 等通用件
├── ui_student.hpp    102   学生 4 页：概览/我的成绩/学业分析/登录记录
├── ui_teacher.hpp    420   教师 4 页：学生管理/成绩录入/排名与统计/导入导出
├── ui_admin.hpp      757   管理员 4 页：人员数据/科目/日志/备份恢复
├── ui_chart.hpp       84   单张柱状图
└── ui_assistant.hpp   87   自然语言助手面板

agent/                      命令行客户端，与 GUI 平级，同样只调 App::dispatch
tests/backend_test.cpp   1989   36 用例 / 630 断言；可执行的需求文档
```

**数据流的总形状**：`GUI/agent/测试 → Request → dispatch(网关) → 路由表 → biz(规则) → repo → file → data/*.txt`。
返回时 `Result{ok, code, msg, data(Table)}` 原路回去，前端只渲染。

---

## 4. 追代码练习（做 3 个就算白盒入门）

1. **登录令牌**：从 `gui/main.cpp` 的登录提交走到 `core/token/token.hpp`。
   答：令牌里有什么？签名怎么算？为什么服务器不需要存会话？过期在哪判断？
2. **绩点与排名**：`core/biz/stats.hpp` 的 `subjectPoint` / `competitiveRanks`。
   答：89 分单科绩点是多少？为什么排名是 1,2,2,4 而不是 1,2,3,4？
   班级人数变化时排名函数输入的是什么表？
3. **备份恢复**：`core/biz/admin_service.hpp` 的 `backup()` / `restore()`。
   答：恢复前为什么先对当前数据做一次快照？（提示：找 `restore after same-second backup`
   这个测试用例，看它在防什么。）
4. **批量操作的原子性**：`admin.createUsers`（admin_service.hpp:145 附近）。
   答：10 行粘贴数据第 7 行学号重复时会发生什么？为什么第 7 行之前的也不写入？
   （对照测试 `caseAdminCreateUsers` 里的"部分无效则全不写"断言。）

---

## 5. 答辩高频问题（设计理由，不是背稿，是可以指到代码行的）

- **为什么无数据库？** 课程项目定位 + 数据量小（班级规模）；文本文件让"仓储层"可视化
  ——打开 `data/score.txt` 就能验证写入了什么。代价是自己做索引（repo 以 id 为键）和并发保护（单进程单写）。
- **为什么动作用注册表而不是 if-else？** `app_routes.hpp` 一张表就是系统的功能清单，
  新增动作只改一处；权限级别、参数说明、agent 工具 schema 都从这张表生成
  （`core/agent/agent_hooks.cpp` 直接读 `ActionSpec` 生成 JSON Schema，不用二次维护）。
- **令牌为什么无状态？** `dispatch` 每次只靠签名+过期时间验证，不查会话表——进程重启
  不掉线、无会话存储可被耗尽；作废手段是换 key（`admin.setKey`）。对比：有状态会话需要
  存储和过期清理，本项目规模下弊大于利。
- **为什么前端不算绩点？** 业务真相只在 `core/biz/stats.hpp` 实现一次。若 GUI 和 agent
  各算一遍，改及格线就要改两处，且必然漂移。这是分层铁律 3 的由来。
- **网关拒绝为什么也写日志？** `app.hpp:69-80` 的 `reject` 会记日志——"谁试图越权"
  是安全审计的一部分。测试 `caseAdminLogsQueryExportClear` 断言了这一点。
- **密码为什么明文？** 已知取舍，刻意排在最后（见记忆/HANDOFF）。答辩口径：数据模型
  与访问控制已把 User 与 Person 分离，替换成哈希只动 `SessionService.login` 一处。

---

## 6. 上手改动的规矩

1. 改设计先改 `docs/DESIGN.md`，再改代码（项目 CLAUDE.md 约定）。
2. 改完跑 `build_tests.bat`，36 用例全绿才算完成；改了数据行为要同步改测试期望。
3. 改 UI 不新增说明性文字（标签/按钮/占位/空状态/错误提示之外不加）。
4. 破坏性操作（删账号/删科目/恢复备份/清日志）前端必须弹确认框，后端一次执行。
