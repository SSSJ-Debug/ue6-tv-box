# 04 · 显示适配：把「糊 + 手机布局」修成 1080p TV，并自动切换

---

## 一、现象

接 HDMI 到显示器，画面**又糊又像手机界面**；而原厂桌面看起来却是清晰的。

## 二、根因（一条命令就能看出来）

```bash
adb shell wm size
#   Physical size: 1920x1080
#   Override size: 480x272      <-- 系统被强制按 480x272 渲染
adb shell wm density
#   Override density: 160       <-- 密度也是手机的
```

系统给**内部小屏**设了 `override size=480x272 / density=160`，
接 HDMI 后**这个覆盖值照样生效** —— 于是
**1080p 输出 ← 480x272 渲染再放大**，必然是糊的。

## 三、解法

### 接 HDMI 时

```bash
wm size 1920x1080
wm density 320      # 320dpi → 960x540dp，这是 Android TV 1080p 标准
```

**必须配套重启桌面**，否则应用会保留旧分辨率的 Surface，出现"布局没变 / 比例错"：

```bash
am force-stop com.dangbei.tvlauncher
am start -n com.dangbei.tvlauncher/com.dangbei.launcher.ui.main.MainActivity
```

### 拔掉 HDMI 时

```bash
wm size 480x272
wm density 160
# 同样必须重启桌面：只改 wm 参数不重启，会保留 1080p 的 Surface 贴到 480×272 小屏上，比例就错了
am force-stop com.dangbei.tvlauncher
am start -n com.dangbei.tvlauncher/com.dangbei.launcher.ui.main.MainActivity
```

> 原厂桌面的行为：拔掉 HDMI 后 vout 切回 `panel` 模式，但原厂桌面会只画一个表情。
> 换成当贝桌面后，小屏也能正常显示完整桌面（480×272 / 160dpi）。

---

## 四、做成自动守护（`hdmi_res.sh`）

源码见 [`deploy/hdmi_res.sh`](../deploy/hdmi_res.sh)，已写进 `install-recovery.sh` 开机自启。

```sh
HPD=/sys/class/amhdmitx/amhdmitx0/hpd_state    # 1=接入 0=断开
# 每 2 秒轮询，状态变化时切换参数并重启桌面
```

要点：

- **两个方向都要重启桌面**（这是"拔线后比例不对"的根因）
- **单实例保护**：`/data/local/tmp/hdmi_res.pid`，防止脚本重复拉起
- 用 `setsid` 后台常驻，日志写 `/data/local/tmp/hdmi_res.log`

### 手动兜底命令（若自动切换失灵）

```bash
# 接 HDMI 后
adb shell "wm size 1920x1080; wm density 320; \
  am force-stop com.dangbei.tvlauncher; \
  am start -n com.dangbei.tvlauncher/com.dangbei.launcher.ui.main.MainActivity"

# 拔掉 HDMI 后
adb shell "wm size 480x272; wm density 160; \
  am force-stop com.dangbei.tvlauncher; \
  am start -n com.dangbei.tvlauncher/com.dangbei.launcher.ui.main.MainActivity"
```

---

## 五、这一章的坑

| 现象 | 根因 | 解法 |
|---|---|---|
| HDMI 画面糊 | override size=480×272 | `wm size 1920x1080` + `wm density 320` |
| HDMI 布局像手机 | 密度过低 | 320dpi（960×540dp） |
| 拔 HDMI 比例错 | 桌面保留旧 Surface | 改参数后**必须重启桌面** |
| 只改 `wm size` 不重启桌面 | 应用保留旧 Surface | 同上 |
