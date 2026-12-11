# 压缩恢复交接（HANDOFF）— 读到本文件即可无缝继续

> 上下文压缩后，先读本文件 + 项目记忆 `student-score-system-design.md`，即可继续。

## 项目状态（一句话）

C++/Dear ImGui 学生成绩管理系统：后端(core/)、GUI(gui/)、服务器 DeepSeek 代理、文档全部完成，真机 E2E 做完（`tests/e2e_report.md` + `tests/e2e_shots/`），后端测试 **35 用例 / 611 断言全绿**（`build_tests.bat`）。现在处于**用户逐条验收前端、我按反馈改**的阶段。

## 用户当前的工作方式（重要）

用户是**逐条提需求、我自己改、他验证**。不要一次做大而全的方案，不要写计划让他确认，直接改。
用户极度反感**界面上多余的说明性文字**（他称之为“把界面当备注写”）。规则：
- 只保留：字段标签、按钮文字、输入框占位(placeholder)、空状态(暂无数据)、错误提示。
- 删除：解释性灰字、操作引导语、格式说明(除非不写就没法用)、与页签名重复的 pageHeader、Alt 键提示。
- 这条是反复被纠正过的，新增界面务必遵守。

## 最近这几轮已完成（2026-12-11 之后）

1. **学生页瘦身**：概览与标签统一；删所有灰字说明/摘要；导出成绩单移到「我的成绩」；「账号」改名「登录记录」；学业分析只留一行“说明”。
2. **教师/管理员瘦身**：删各页页头描述、提示、Alt 提示。`tabSwitchHint` 已删除（Alt+1~N 键位本身保留，只是不显示提示）。
3. **助手面板**：回复/工具回显改 `TextWrapped` 自动折行（修复长文本被右边框截断）。
4. **教师·分数分布重做**：原把全班所有科目混算人次（语义错）。现 `stats.distribution` 加可选 `subject`：空=全科合计(人次)，指定=单科(人数)；前端加科目下拉；图表改成单张全宽柱状图（单色、x 轴在下方、每柱标数值、y 轴 0 与上限）。
5. **管理员三模块合并**：账号/数据/成绩 → **「人员数据」一页**（全量总表 + 右侧详情）。页签现为 4 个：人员数据 / 科目 / 日志 / 备份恢复。
   - 详情：学生可改姓名/性别/手机、年级/班级、逐科成绩（可删该科、可补录未录科目）；教师可改资料、所带班级可逐条移除+添加；底部账号操作（重置密码/停用/启用/删除）。
   - 新建账号弹窗支持「单个 / 批量粘贴」（批量每行一账号，S/T 前缀识别角色）。
6. **批量账号操作**：勾选多人 → 启用/停用/重置密码/删除（全部走确认框）。**批量调班已按用户要求删除**。
7. **全选/全不选**：工具栏按钮 + 表头复选框，自动排除管理员；**管理员行不显示勾选框**（最后一条 b210ec7）。
8. 后端新增：`admin.roster`（全量总表，固定 12 列含总分/平均/绩点，支持 level/keyword 过滤）、`admin.batchEditPerson`（批量原子改资料/调班，前端已无入口，**保留给语言助手整班调班用**）。

## 关键代码位置

- `core/biz/admin_service.hpp`：`roster()` / `batchEditPerson()` / `createUsers()` / `resetPassword()` / `editPerson()`
- `core/biz/stats.hpp`：`distributionTable(c, grade, cls, subject="")`、GPA/竞争排名
- `core/biz/services.hpp`：`distribution()` handler（已传 subject）
- `core/app_routes.hpp`：所有动作注册（38+ 个）
- `gui/ui_admin.hpp`：管理员全部（tabRoster 是主页面）
- `gui/ui_teacher.hpp`：`loadSubjects()`/`reloadDistribution()`/`subjects`/`subjIdx` 供分数分布科目切换
- `gui/ui_chart.hpp`：`barChart()`（单张柱状图），`barColor()`
- `gui/ui_common.hpp`：`labelOf`/`valueOf` 中文映射、`ResultView::render(id,maxH,fill)`、`formInput`/`formCombo`、`dangerButton`
- `gui/ui_student.hpp`、`gui/ui_assistant.hpp`

## 构建与验证

- 后端测试：`cmd.exe //c "<项目绝对路径>\build_tests.bat"`（在 bash 里必须用 cmd 全路径调用）
- GUI：`cmd.exe //c "<项目绝对路径>\build.bat"` → `bin/score_manager.exe`
- g++ 在 `C:\Users\caoyi\tools\mingw64\bin`，需 `-static`。编译零警告。
- 改动后必须跑 `build_tests.bat` 确认 35 用例 611 断言全绿；改了数据行为的记得同步测试期望。

## 真机测试配方（deskcrew，已验证）

**坑**：deskcrew `see` 坐标是物理像素、ImGui 按 DPI 逻辑坐标；窗口未激活时后台 type 落不进输入框；**对 InputFloat/部分 InputText 的合成键盘不稳**（这是已知限制，不是你改坏了）。

启动+登录（用 PowerShell Start-Process 清空环境变量，避免 deskcrew 继承旧的 SM_AUTOLOGIN）：
```bash
cd "C:/Users/caoyi/Desktop/面向对象/学生成绩管理系统改"
powershell.exe -NoProfile -Command '
$env:SM_AUTOLOGIN=$null
Start-Process -FilePath "<项目>\bin\score_manager.exe" -WorkingDirectory "<项目>"
Start-Sleep -Milliseconds 3800
Add-Type @"
using System; using System.Runtime.InteropServices;
public class W { [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h,int n);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h); }
"@
$p=Get-Process score_manager | Select-Object -First 1; [W]::ShowWindow($p.MainWindowHandle,3)|Out-Null; [W]::SetForegroundWindow($p.MainWindowHandle)|Out-Null; "ok"'
deskcrew windows | grep -i score   # 拿窗口号 wN
```
- 先 `deskcrew shot <win> -f` 再 `click X,Y`（只用 shot 的 PNG 像素坐标，1356×847 坐标系）。
- 登录框：账号(676,439) 密码(676,495) 登录(676,534)（注意：副标题改两行后坐标已下移，用最新 shot 量）。
- 切页：`deskcrew do "key alt+1..4"`（学生/教师/管理员各自序号见 ui_*.hpp 的 debugTabFlag）。
- 每步 shot 核对。窗口不要移动/缩放。
- 截图归档：`deskcrew file copy "C:\Users\caoyi\.deskcrew\shots\Claude-Code-<win>.png" "<项目>\tests\e2e_shots\NN_name.png"`。
- 数据还原：`git checkout -- data/`。

## 未完成 / 待定

1. **用户正在逐条验收前端**（最新：管理员勾选框）。等他继续提。
2. 科目页是否合并进人员数据——我建议**独立保留**（科目是全局配置，非个人维度），已向用户说明，等其决定。
3. `admin.batchEditPerson` 前端无入口，保留给语言助手做整班调班（用户曾表示想用助手做班级批量操作）。
4. `admin.setKey` / `admin.setTtl` / `admin.classList` / `admin.editPerson` 中的某些能力前端仍无入口（历史遗留清单）。
5. 已知遗留：`~$...docx` 是 Word 锁文件，未跟踪，勿提交。

## 服务器（与前端无关）

LLM 代理 39.107.115.194:80（systemd `llm_proxy` → DeepSeek，本地 key cyj666），`data/agent.ini` 已配。详见项目记忆。
