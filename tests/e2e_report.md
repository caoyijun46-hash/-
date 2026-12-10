# 前端真机测试报告（E2E）

> 方式：用 deskcrew 对正在运行的 `bin/score_manager.exe` 做**真实鼠标点击 + 键盘输入**，每步截图核对画面，改值后核对 `data/` 文件确认后端确实落盘。
> 时间：2026-12-11。截图证据在 `tests/e2e_shots/`。测试后 `data/` 已 `git checkout` 还原为种子数据。

## 结论

核心业务全链路真实交互通过；测试中发现并修复 **4 个真问题 + 若干易用性问题**，后端 33 用例 / 575 断言全绿。

## 逐项结果

| # | 功能 | 结果 | 证据 |
|---|------|------|------|
| 1 | 登录（教师/学生/管理员）、错误密码提示 | PASS | 00_login, 00b/01_login_error |
| 2 | 教师·学生管理：点行→右侧编辑→改手机号→保存→toast＋列表刷新 | PASS | 01_teacher_home, 03_teacher_edit_form, 04_teacher_save_toast |
| 3 | 教师·成绩录入：点学生→右侧成绩表→空表单报错→录入语文 91→后端落盘＋总分/绩点/名次即时更新 | PASS | 10_teacher_score_entry_list, 11_teacher_score_saved |
| 4 | 教师·排名与统计：总分排名 / 各科统计 / 分数分布（柱状图＋堆叠条） | PASS（修复后） | 12_teacher_distribution, 13_teacher_subject_stats |
| 5 | 教师·导入导出：导出成绩单（文件生成＋路径 toast）→ 扫描 exports→选文件→导入闭环 | PASS（修复后） | 14_teacher_export, 15_teacher_import_ok, 16_teacher_import_notfound |
| 6 | 用户菜单·修改密码：旧密码错→提示“旧密码错误”；改成功后新密码可登录 | PASS | 17_teacher_change_password |
| 7 | 学生 S001·概览 / 我的成绩 / 学业分析 / 账号（含导出个人成绩） | PASS | 20–24 |
| 8 | 管理员·账号列表（两栏）→ 新建 S006 → 列表刷新 + 初始密码 toast | PASS | 30, 31, 32 |
| 9 | 管理员·删除账号确认框 → 取消不删 / 确认执行 → 删除＋列表即时移除＋`删除完成` | PASS（修复后） | 33_admin_confirm_cancel, 34_admin_delete_done |
| 10 | 管理员·科目 / 日志（操作名中文化、倒序） / 立即备份（backups/ 生成 5 文件） | PASS | 35, 36, 37 |
| 11 | 内置自然语言助手：问“有哪些学生账号”→ 正确调工具、返回 5 名学生明细 | PASS（修复后） | 40_assistant_ok |

## 发现并修复的问题

### 真 bug（会导致崩溃 / 功能失效 / 结果错误）

1. **崩溃：点“分数分布”触发 ImGui 断言 `PopStyleColor() too many times`**
   - 原因：`tabStats` 子视图按钮里先 `if(sub==i) Push`，按钮按下改 `sub=i` 后又 `if(sub==i) Pop`，同一帧 Push/Pop 不配对。
   - 修复：用同一帧的局部布尔 `pushed` 配对（`gui/ui_teacher.hpp`）。全仓库其余 Push/Pop 已核对平衡。

2. **管理员所有“需确认”的操作（删除/停用/重置密码）点确认框根本不弹出**
   - 原因：`askConfirm()` 在**子窗口 ID 栈**内调用 `OpenPopup("确认操作")`，而 `confirmModal()` 在根级栈 `BeginPopupModal`，ID 不匹配，弹窗永不显示。
   - 修复：把 `OpenPopup` 移到 `confirmModal()` 内、与 `BeginPopupModal` 同栈（`gui/ui_admin.hpp`）。

3. **管理员账号列表“新建后看不到新账号”**
   - 原因：列表高度固定 340，但可视区约 200px，新行落在可视区外被截断，看起来像“没反应”。
   - 修复：账号页改为**两栏**（左列表自适应整高可滚动、右固定操作区），列表能滚动、操作区常驻（`gui/ui_admin.hpp`）。

4. **内置助手“查学生”答“没有学生账号”，与真实数据相反**
   - 原因：工具参数无取值约束，模型把 `level` 传成 `"student"`，后端只认 `1/2/3` → 过滤成空结果。
   - 修复：工具 JSON Schema 为 `level/enabled/gender/order/kind/subject` 补 `enum`/`description`，模型改传 `level=1`，返回正确（`core/agent/agent_hooks.cpp`）。

### 错误提示不明确

5. **导入不存在的文件提示“文件解析失败：文件为空”（误导）**
   - 修复：`file::exists()` 判断，不存在时返回 `NOT_FOUND` + “找不到文件：<路径>”；真正空文件才提示为空。
   - 顺带：教师导入页新增“扫描 exports/”按钮＋文件下拉，避免手打路径（旧扫描代码把子目录 `continue` 掉导致 0 个文件，已一并修正）。
   - 后端测试相应用例期望由 `INVALID` 更新为 `NOT_FOUND`（行为改进）。

### 易用性

6. 顶部标签栏加 **Alt+1~N 键盘切页**，页面内给出提示（ImGui TabBar 原本不支持键盘切换）。
7. 登录副标题被面板裁切 → 拆成两行完整显示。
8. 修改密码弹窗“确认新密码”标签被截断、密码框过窄 → 重排为定宽标签＋合适输入框。
9. 登录成功后清空账号/密码框，避免退出后残留他人账号（共用机器场景）。

## 已知限制

- deskcrew 合成点击对 **ImGui 顶部 TabBar** 命中率低（按钮/表格行/弹层均正常），故切页改用新加的 Alt+数字键（这也是真实用户可用的键位）。
- 数据为测试建立/删除过（S006 已删、T001 密码曾改动已改回、S003 语文曾改 91），结束时已 `git checkout -- data/` 还原。
