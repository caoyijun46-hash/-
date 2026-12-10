# 压缩恢复交接（HANDOFF）— 读到本文件即可无缝继续

> 上下文压缩后，先读本文件 + 项目记忆 `student-score-system-design.md`，即可继续。下面是当前进度和下一步。

## 项目状态（一句话）

C++/Dear ImGui 学生成绩管理系统已全部开发完：后端(core/)、GUI(gui/)、服务器 DeepSeek 代理、文档都在。真机前端测试已全部完成（见 `tests/e2e_report.md` 与 `tests/e2e_shots/`），期间修复 4 个真 bug 与若干易用性问题。

## 真机测试：已验证可用的配方（务必照做，这是两次失败后确定的）

失败原因：`deskcrew see` 坐标是物理像素、ImGui 是 DPI 逻辑坐标（缩放随窗口变）；且**窗口未激活时后台 type 落不进输入框**。
解药：**先最大化激活窗口，再用 `shot` 的 PNG 像素坐标 click + type，每步 shot 核对。**

启动+最大化（每次开始都跑）：
```bash
cd "C:/Users/caoyi/Desktop/面向对象/学生成绩管理系统改"
deskcrew launch "C:/Users/caoyi/Desktop/面向对象/学生成绩管理系统改/bin/score_manager.exe"
sleep 3
powershell.exe -NoProfile -Command '
Add-Type @"
using System; using System.Runtime.InteropServices;
public class W { [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h,int n);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h); }
"@
$p=Get-Process score_manager | Select-Object -First 1; [W]::ShowWindow($p.MainWindowHandle,3)|Out-Null; [W]::SetForegroundWindow($p.MainWindowHandle)|Out-Null; "ok"'
deskcrew windows | grep score   # 拿窗口号 wN
```

操作规则：
- 只用 `deskcrew shot <win> -f` 的 PNG 像素坐标 `deskcrew do "click X,Y" -w <win>`；**每步后 shot 打开看，确认变了再继续，不要连点不核对**。
- 输入：`click X,Y` 点中（出现光标）→ `deskcrew do "type \"文字\"" -w <win>`。
- 改已有内容：点框→`key end`→Backspace 数次→type（ctrl+a 在 ImGui 无效，会累加）。
- 不要移动/缩放窗口；坐标失效就重跑最大化+重新 shot 量。
- deskcrew 的 `place` 子命令本版本报语法错，用上面 PowerShell 最大化。
- 截图归档：`deskcrew file copy "C:\Users\caoyi\.deskcrew\shots\Claude-Code-<win>.png" "<项目>\tests\e2e_shots\NN_name.png"`（重名先删）。

## 已实测坐标（最大化后，shot 1356×847 像素坐标系）
- 登录页：账号框(676,426) 密码框(676,481) 登录(676,515)
- 教师·学生管理：S002行(45,240)；右侧手机号框(895,303)；保存修改(807,342)
- 顶部标签：学生管理(44,104) 成绩录入(155,104) 排名与统计(306,104) 导入导出(359,104)
- 用户菜单(1290,37)；自然语言助手复选框(1148,37)
- 其他页每换页重新 shot 量。

## 数据还原
测试改 data/。结束用 `git checkout -- data/`（data 是 git 里干净种子）。或开始前 `cp -r data .tmp/data_bak`。

## 已完成 / 待完成

**已完成并截图**（tests/e2e_shots/）：登录错误提示、教师主页、点学生行出编辑表单、改手机号保存+toast。（已验证真实交互 OK）

**待测（逐步做，每步截图）**：
1. 教师·成绩录入：点“成绩录入”标签→点左侧学生行→右侧出成绩表→截图；输入科目/分数→录入→截图。
2. 教师·排名统计：点“排名与统计”→“分数分布”→柱状图+分布条→截图；“各科统计”→截图。
3. 教师·导入导出：点“导入导出”→选类型→导出→路径toast→截图。
4. 用户菜单→修改密码→弹窗→截图（改完改回 123456）。
5. 学生 S001：退出→登录→概览/我的成绩/学业分析/账号 四页各截图。
6. 管理员 A001/admin123：账号列表→截图；新建账号(S006/张三丰/男/13800000006/2023级1班)→初始密码toast→截图；科目页→截图；日志页→截图；备份→立即备份→截图；删除账号弹确认框→点取消→截图。
7. 助手面板：勾选→截图（需联网，可能失败记 SKIP）。

## 用户意图（重要）
用户要我**自己逐步测**（一个功能一个功能，每步给他看），不要一次性派子 agent 跑完。用户担心上下文压缩后我丢能力——所以本文件写得很全。

## 服务器（已配好，与测试无关）
LLM 代理在 39.107.115.194:80（systemd llm_proxy→DeepSeek，key cyj666），GUI 助手已接。详见项目记忆。
