# E2E 真机测试执行配方（已验证可用）

> 结论：ImGui 自绘 + DPI 1.4 缩放 + 窗口未激活时，deskcrew 后台输入落不进输入框。
> **唯一可靠的组合是：先把窗口最大化并激活，再用 shot 的 PNG 像素坐标点击 + type。** 已实测全流程通过（登录→选学生→改手机号→保存→toast）。

## 启动与最大化（每次都必须做）

```bash
cd "C:/Users/caoyi/Desktop/面向对象/学生成绩管理系统改"
deskcrew launch "C:/Users/caoyi/Desktop/面向对象/学生成绩管理系统改/bin/score_manager.exe"
sleep 3
# deskcrew 的 place 子命令在本版本报语法错，用 Win32 ShowWindow(3) 最大化并激活
powershell.exe -NoProfile -Command '
Add-Type @"
using System; using System.Runtime.InteropServices;
public class W { [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h,int n);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h); }
"@
$p=Get-Process score_manager | Select-Object -First 1; [W]::ShowWindow($p.MainWindowHandle,3)|Out-Null; [W]::SetForegroundWindow($p.MainWindowHandle)|Out-Null; "ok"'
deskcrew windows | grep score   # 拿窗口号 wN
```

## 操作规则

1. **始终用 `deskcrew shot <win> -f` 的 PNG 像素坐标点击**。`see` 的坐标是物理像素，不可用。
2. 输入框：`click X,Y` 点中（出现光标）→ `deskcrew do "type \"文字\""`。
3. 输入框已有内容要改：点框 → `key end` → 按 Backspace 数次清空 → type 新值（`ctrl+a` 在 ImGui 无效，会累加）。
4. 每步 `shot` 验证画面变化；窗口不要移动/改大小，否则坐标失效，重跑最大化。
5. 窗口名「学生成绩管理系统」。

## 已实测坐标（最大化后，shot 1356×847 像素坐标系）

- 登录页：账号框 (676,426)、密码框 (676,481)、登录按钮 (676,515)
- 教师学生管理：S002 行 (45,240)；右侧手机号框 (895,303)；“保存修改”按钮 (807,342)
- 顶部标签：学生管理(44,104) 成绩录入(155,104) 排名与统计(306,104) 导入导出(359,104)
- 用户菜单 (1290,37)；自然语言助手复选框 (1148,37)
- 其余坐标每换页重新 shot 量。

## 每步截图归档

`deskcrew shot <win> -f` → 文件覆盖在 `C:\Users\caoyi\.deskcrew\shots\Claude-Code-<win>.png`。
立刻 `deskcrew file copy "C:\Users\caoyi\.deskcrew\shots\Claude-Code-<win>.png" "<项目>\tests\e2e_shots\NN_name.png"`（目标不存在才写，重名先删）。

## 数据还原

测试会改 data/。开始前 `cp -r data .tmp/data_bak`；结束 `rm -rf data && cp -r .tmp/data_bak data`（或 `git checkout -- data/`，因为 data 在 git 里是干净种子）。
