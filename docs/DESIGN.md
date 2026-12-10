# 架构与业务规则（唯一事实源）

> 任何实现与本文冲突，以本文为准；要改行为，先改本文。

## 1. 数据模型

所有实体以 `id` 为主键。`Repo` 以 id 建索引。

```cpp
enum class Level : int { Student = 1, Teacher = 2, Admin = 3 };

struct User   { std::string id; std::string password; Level level; bool enabled; };  // 根实体
struct Person { std::string id; std::string name; std::string gender; std::string phone; };
struct Class  { int grade; std::string className; };

struct Student : Person { Class classInfo; };
struct Teacher : Person { std::vector<Class> classes; };

struct ScoreItem { std::string subject; double value; };
struct Score     { std::string id; std::vector<ScoreItem> items; };  // id = studentId

struct Subject  { std::string name; double min; double max; double credit; };
struct Settings { std::vector<Subject> subjects; std::string key; long long ttl; };

struct AuthCtx  { std::string id; Level level; long long expireAt; };
struct LogEntry { std::string time; std::string actorId; Level level; std::string funcName; bool ok; std::string detail; };
```

- 密码在全部功能完成后再加哈希，当前存明文。
- `Subject.credit` 原为 `gpa`，语义是**学分**。
- 管理员只有 `User`，无 `Person`。这是唯一允许缺 `Person` 的情况。
- `Score` 一条 = 一个学生的完整成绩单，`id` 即 studentId。

### 依赖不变量

- `User` 是根；`Person`/`Student`/`Teacher` 必须有对应 `User`；`Score` 必须挂在存在的 `Student` 上。
- 删 `User` 级联删 `Person` 及 `Score`。
- 装载时孤儿数据跳过并记 FAIL，不阻断启动。
- **启动校验**：`level == Admin` 的 User 恰好一条，否则拒绝启动。
- `id` 全局唯一（user/student/teacher 同一命名空间）。

## 2. 文件层

`data/` 下六个文件，`|` 分隔，无转义（名字/科目不含分隔符）。

| 文件 | 每行格式 |
|---|---|
| `user.txt` | `id\|password\|level\|enabled`（level: 1/2/3，enabled: 0/1） |
| `student.txt` | `id\|name\|gender\|phone\|grade\|class` |
| `teacher.txt` | `id\|name\|gender\|phone\|grade:class;grade:class;...` |
| `score.txt` | `id\|科目:分数,科目:分数,...` |
| `config.txt` | 每科目一行 `name\|min\|max\|credit`；另有 `key=...` 与 `ttl=...` 行 |
| `log.txt` | `time\|actorId\|level\|funcName\|OK/FAIL\|detail` |

- 文件层只做：按行读成 `vector<string>`、整文件写、追加一行。
- 解析层只做：行 → 对象 / 对象 → 行，不做交叉校验。
- 交叉校验在装载与业务层。

## 3. 前后端契约

```cpp
using Row   = std::vector<std::string>;
using Table = std::vector<Row>;                 // 第 0 行是表头

struct Request { std::string action; std::unordered_map<std::string,std::string> params; };
struct Result  { bool ok=false; Code code; std::string msg; Table data; };
struct ActionSpec { std::string action; Level level; std::string desc; std::vector<std::string> params; };

AuthResult login(id, pwd);          // 令牌之前，单列
Result     dispatch(token, Request); // 一切业务的唯一入口
```

- 参数具名 `map<string,string>`；数字在 Biz 里 `stod` 解析，失败 `INVALID`。
- 返回一律 `Table`，第 0 行表头；单值/路径也进 `data`；`msg` 只给人看。
- 动作名 `域.方法` 字符串，注册表 `ActionSpec` 供前端菜单与 agent 使用。
- `Code`：`OK / DENIED / NOT_FOUND / INVALID / CONFLICT / IO / ERR`。
- 批量参数约定：`count=N` + `r{i}.field`。语义 all-or-nothing。

## 4. 令牌

- `token = base64(id|level|expireAt|sig)`，`sig = hash(key + "id|level|expireAt")`。
- 无状态；过期重登；登出仅前端丢弃令牌；改密不使旧令牌失效。
- 改 `key` 后所有已发令牌失效（含当前操作者，下一个请求起）。
- 网关每次请求重查 `enabled` 与用户存在性。

## 5. 分层与校验

```
前端 → 网关(验签名/过期/enabled/level 路由) → Biz(授权 + 输入校验 + 改 Repo) → guard 统一写日志 → 返回
```

| 层 | 校验 |
|---|---|
| 网关 | 签名、过期、用户存在、enabled、level→Biz；**拒绝也记 FAIL 日志**（actorId 未知记为 `?`） |
| 业务 | 授权（student 仅自己；teacher 仅本班；admin 全部）+ 输入合法性 |
| 数据 | 科目存在、分数区间、id 唯一、引用存在 |

- 授权判定：`ctx.level >= spec.level`（网关），业务层再查归属。
- 日志由 `guard` 在业务出口统一落一条，**成功和失败都记**。

## 6. 业务动作清单

### 6.1 会话（SessionService，跨级别）

| action | params | 说明 |
|---|---|---|
| `auth.login` | `{id,password}` | 成功签发令牌；失败区分：不存在 `NOT_FOUND`/密码错 `INVALID`/禁用 `DENIED`。成功记日志 |
| `session.loginRecords` | `{}` | 查日志过滤 `funcName=auth.login && actorId=ctx.id`，时间倒序 → `{时间,身份}` |
| `session.changePassword` | `{oldPassword,newPassword}` | 验旧密码；新密码 ≥6 位；成功记日志 |

### 6.2 个人信息 / 成绩 / 学情（共享，按 ctx 验权）

| action | params | data |
|---|---|---|
| `person.info` | `{id?}` | 字段/值两列，含 role；Student 仅自己、Teacher 本人+本班、Admin 任意 |
| `score.view` | `{id?}` | 按 Settings 全量构表，未录 `-`，尾行总分/平均；教师/非学生 → `NOT_FOUND` |
| `stats.personal` | `{id?}` | 统计项\|数值\|班级排名\|班级人数；绩点、总分、平均、各科；竞争排名 |

- `score.view` 总分/平均只统计已录科目；全科未录则 `-`。
- `stats.personal` 绩点 = Σ(单科绩点×credit)/Σcredit，单科绩点 = `score<60 ? 0 : score/10-5`；未录科目不参与排名。

### 6.3 教师（限本班）

| action | params | 说明 |
|---|---|---|
| `teacher.students` | `{grade,class,keyword?}` | 一行一学生；keyword 模糊匹配 id/name |
| `teacher.editStudent` | `{id,name?,gender?,phone?}` | 部分更新；id 不可改；phone 必填 11 位；grade/class 不可改；返回整行 |
| `teacher.setScore` | `{id,subject,value}` | 科目须在 Settings；分数按该科 min/max；返回整份成绩表 |
| `teacher.delScore` | `{id,subject}` | 无该科成绩 `NOT_FOUND` |
| `teacher.ranking` | `{grade,class,subject?,order?}` | 后端算名次；竞争排名 1,2,2,4；缺录不参与；`order` 默认 desc |
| `teacher.stats` | `{grade,class}` | `{科目,平均,最高,最低,及格人数,不及格人数,及格率,已录人数}`，及格线 60 |
| `teacher.export` | `{grade,class,kind}` | kind ∈ info/scores/ranking/stats → `{路径}` |
| `teacher.import` | `{grade,class,file}` | all-or-nothing；仅本班学生/科目；返回逐行错误 |

### 6.4 学生（只读本人）

| action | params | 说明 |
|---|---|---|
| `student.export` | `{subject?}` | 个人成绩报表 → `{路径}` |

### 6.5 管理员（全量）

| action | params | 说明 |
|---|---|---|
| `admin.listUsers` | `{level?,keyword?,enabled?}` | 账号列表 |
| `admin.createUsers` | `{count, r{i}.id/name/gender/phone/grade/class/classes/password}` | 批量原子；level 仅 Student/Teacher；默认密码 123456 |
| `admin.deleteUsers` | `{count, r{i}.id}` | 批量；不可删管理员；级联删 Person+Score |
| `admin.setEnabled` | `{count, r{i}.id, r{i}.enabled}` | 批量；不可停用管理员 |
| `admin.resetPassword` | `{count, r{i}.id, newPassword?}`，或逐条 `r{i}.newPassword`，或 `{id:"*"}` | 逐条密码优先于顶层；缺省 123456；不可重置管理员 |
| `admin.editPerson` | `{id,name?,gender?,phone?,grade?,class?,classes?}` | 单条；角色由后端解析；学生 grade/class 成对；教师 classes |
| `admin.setScore` | `{id,subject,value}` | 任意学生；受区间约束 |
| `admin.delScore` | `{id,subject}` | 任意学生 |
| `admin.setScoreSheet` | `{id, "科目":"分", ...}` | 传到的覆盖、没传不动；原子 |
| `admin.setKey` | `{key}` | 改后所有令牌失效；日志不记 key 值 |
| `admin.setTtl` | `{ttl}` | 正整数（建议 ≥60）；仅新令牌 |
| `admin.subject.add` | `{name,min,max,credit}` | 名字禁含 `\| : , ; =`；重名 CONFLICT |
| `admin.subject.edit` | `{name,min?,max?,credit?}` | 改 min/max 把超限分数钳到边界并写回；返回钳改条数 |
| `admin.subject.del` | `{name}` | 全量删所有学生该科成绩；至少保留一个科目 |
| `admin.subject.list` | `{}` | 科目配置 |
| `admin.classList` | `{}` | 班级名 + 人数（由 Student 聚合） |
| `admin.logs.query` | `{actorId?,funcName?,from?,to?,result?,keyword?}` | 日志检索 |
| `admin.logs.export` | 同 query | 导出 → `{路径}` |
| `admin.logs.clear` | `{before?}` | 仅管理员；前端高危确认；清空本身记日志 |
| `admin.backup` | `{}` | 复制五个 txt（不含 log）到 `backups/YYYY-MM-DD_HHMMSS/` |
| `admin.backupList` | `{}` | 备份列表时间倒序 |
| `admin.restore` | `{path}` | 先自动快照、全量校验通过才写回、重载内存、key 变则令牌全失效 |

### 6.6 通用

| action | params | 说明 |
|---|---|---|
| `system.actions` | `{}` | 返回 ≤ 当前 level 的 ActionSpec 列表 |
| `stats.distribution` | `{grade,class}` | `{分数段,人数}`，段：<60/60-69/70-79/80-89/90-100，全科合计人次 |

## 7. 日志

- 格式 `time|actorId|level|funcName|OK/FAIL|detail`；前 5 个 `|` 之后整体为 detail，detail 内禁 `|`。
- `time` 为现实时间 `YYYY-MM-DD HH:MM:SS`。
- `detail` 由每个业务自己拼，无统一 schema。
- 成功与失败都记：业务层由 guard 统一落；**网关层拒绝（无效令牌、过期、禁用、权限不足、未知动作）也落 FAIL**。

## 8. 备份 / 恢复

- 程序非常驻，无自动备份；管理员手动触发；不设上限、不自动清理。
- 备份范围：user/student/teacher/score/config 五个文件，不含 log。
- 恢复：整包、先快照当前、全量校验通过才写回、写回后重载内存。

## 9. 导入 / 导出

- 导出目录固定 `exports/<类别>/`，文件名 `<名>_<YYYY-MM-DD_HHMMSS>.txt`。
- **导出格式即导入标准格式**（闭环）。
- 导入 all-or-nothing；前端导入前弹确认；后端一次执行。

## 10. 前端分工

- 后端只做业务真相；前端只做渲染、本地排序、分页、格式化、绘图。
- 破坏性操作前端弹确认框。
- 前端不访问文件系统、不自己扫 txt；导出/备份路径由后端返回。
