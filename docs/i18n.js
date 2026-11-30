/* FloatingBall GitHub Pages — Bilingual i18n Dictionary (EN + zh-CN) */
(function () {
  "use strict";

  var SUPPORTED = ["en", "zh-CN"];
  var LANG_KEY = "floatingball_lang";

  var I18N = {
    en: {
      "nav.story": "Origin Story",
      "nav.surfaces": "Live Demos",
      "nav.forkAi": "Fork for AI",
      "nav.gestures": "Gestures",
      "nav.arch": "Architecture",
      "nav.install": "Install",
      "nav.get": "Get Started",
      "nav.menu": "Menu",
      "nav.closeMenu": "Close menu",
      "media.zoom": "Inspect Full Screen",
      "video.pause": "Pause",
      "video.play": "Play",
      "video.pauseAria": "Pause demo video",
      "video.playAria": "Play demo video",
      "hero.badge": "Native C++20 & Qt 6 · macOS 26/27 Liquid Glass · Linux KDE Wayland · GPL-3.0",
      "hero.title": "Built for Touchscreens.\nEnded Up Replacing the Status Bar.",
      "hero.lead": "Started to put desktop touchscreens to real use, ended up replacing the status bar so 100% of the screen belongs to your apps — and open-sourced as a battle-tested native starter kit meant to be forked and fed to your AI coding agent to build your own personal floating ball.",
      "hero.ctaDemos": "Watch Live Demos",
      "hero.ctaFork": "Fork & Feed to AI Agent",
      "hero.ctaInstall": "Build & Nix Flake",
      "hero.ctaGithub": "GitHub",
      "plat.mac": "macOS 26/27+ (Liquid Glass)",
      "plat.linux": "Linux KDE Plasma Wayland (LayerShell)",
      "plat.win": "Windows Touch Parity (Phase 2)",
      "hero.switchLabel": "Hero preview mode",
      "hero.modePk4Fan": "Linux · 0px Status Bar + Radial Fan",
      "hero.modePk4Cap": "Linux · Fullscreen Edge Capsule",
      "hero.modeMm4Fan": "macOS · Liquid Glass + 22 Apps Fan",
      "hero.capPk4Fan": "KDE Plasma Wayland (pk4): 0px top bar, 0px taskbar — 100% edge-to-edge app canvas with 18+ live apps blooming directly from FloatingBall.",
      "hero.capPk4Cap": "KDE Plasma Wayland (pk4): Auto-tucked Vertical Edge Capsule in fullscreen — zero status bar pixels lost while clock, battery & radar remain visible.",
      "hero.capMm4Fan": "macOS 26/27 Liquid Glass (mm4): 22+ live apps organized across 3 deterministic A→Z concentric outer rings with glowing hover preview pills.",
      "m1.label": "Status Bar Overhead",
      "m1.sub": "Hand 100% of your display back to apps",
      "m2.label": "Press · Slide · Release",
      "m2.sub": "MIUI Quick Ball ergonomics · zero focus steal",
      "m3.label": "Open Windows Mapped",
      "m3.sub": "Concentric rings · deterministic A→Z / Pinyin",
      "m4.label": "Dock & Tray Footprint",
      "m4.sub": "LSUIElement & LayerOverlay · single-instance IPC",
      "story.kicker": "The Origin Story",
      "story.title": "Born to Wake Up the Touchscreen. Evolved to Retire the Status Bar.",
      "story.lead": "Desktop OS bars steal permanent pixels at the top and bottom of every screen while staying awkward to tap by thumb. FloatingBall packs the entire system chrome into a single floating instrument that disappears when you don't need it.",
      "s1.title": "Put the Touchscreen to Real Work",
      "s1.desc": "Whether lounging with a Linux 2-in-1 touchscreen or tapping a touch display on macOS, tiny traffic-light buttons, distant top menus, and narrow taskbar icons break flow. Docking a thumb-ready radial orb on your screen bezel makes switching apps, pasting, scrolling, and capturing effortless.",
      "s2.title": "A Complete Status Bar Inside 60px",
      "s2.desc": "The dual-line 24H clock flashes your active IME (双 / EN) while concentric micro-gauges show live Battery + Brightness on laptops, or Mach /proc Memory + CPU + Disk on desktops — plus Wi-Fi signal dots, mic/camera privacy lights, and directional unread-message radar dots.",
      "s3.title": "100% Full-Bleed Canvas for Apps",
      "s3.desc": "Once every window, tray icon, quick toggle, and notification lives one tap away on the orb, you can hide the OS panel and Dock completely. Enter fullscreen video, code, or games and the orb automatically tucks into an ultra-slim Vertical Edge Capsule — or push it into the bezel manually anytime.",
      "s4.title": "Fork & Feed to Your AI Agent",
      "s4.desc": "Everyone's desktop habits are deeply personal — one author's proxy toggles, shortcuts, and ring layout can't fit everyone. FloatingBall solves the gnarly native OS plumbing and headless tests so you can fork the repo, hand it to your AI coding agent, and reshape it into your ideal orb in minutes.",
      "fork.kicker": "Built to Be Forked · Agent-Friendly Native Base",
      "fork.title": "Don't Adapt to My Workflow. Fork It and Feed It to Your AI Agent.",
      "fork.lead": "A personal desktop launcher, Control Center, and radial hub is inherently opinionated — it's nearly impossible for one configuration to fit every user. Instead of turning FloatingBall into a bloated settings maze, the hard native OS work is done for you so your AI coding agent (Claude Code, Codex, Antigravity, Cursor) can tailor it directly to your own machine.",
      "fr1.tag": "Hard OS Plumbing Solved",
      "fr1.title": "Skip the 80% Boilerplate Agents Struggle With",
      "fr1.desc": "Non-activating macOS NSPanel + NSGlassEffectView, Wayland LayerShellQt overlays, KWin 6 window bridges, Mach / /proc telemetry, and single-instance IPC are already wired cleanly.",
      "fr2.tag": "Closed-Loop Verification",
      "fr2.title": "Built-In Headless Tests & Nix Flake",
      "fr2.desc": "Your agent can edit panels, swap tiles, or invent new gestures and immediately run ctest (touch-ux, telemetry-orb, macos-parity) or nix build to prove everything still builds and passes.",
      "fr3.tag": "Zero Lock-In · GPL-3.0",
      "fr3.title": "Own Every Pixel, Gesture & Integration",
      "fr3.desc": "Swap Mihomo for Tailscale or WireGuard, replace Quick Deck buttons with your own scripts, change the watch face, or add Hyprland/Windows hooks — your fork is 100% yours.",
      "fork.promptsTitle": "Copy a Starter Prompt Straight Into Your AI Agent",
      "fork.ctaBtn": "Fork on GitHub",
      "p1.tag": "Control Center",
      "p1.prompt": "In FloatingBall, replace the Mihomo row in SystemPopover with a Tailscale exit-node toggle using `tailscale status --json`, keep the same Liquid Glass Bento styling, and verify with ctest.",
      "p2.tag": "Orb Watch Face",
      "p2.prompt": "Add a new MetricSlot::Pomodoro arc and preset to StatusOrbRenderer and OrbFaceStudio so the top arc counts down my 25-minute focus sessions and flashes emerald when done. Verify with telemetry-orb-workflow.",
      "p3.tag": "Quick Deck & Shortcuts",
      "p3.prompt": "Customize QuickDeck tiles for my workflow: add one-tap Audio Output Switcher, Obsidian Quick Capture, and AeroSpace / KWin workspace next/prev tiles, keeping 58pt touch targets and non-activating behavior.",
      "cap.tag": "Live Capture · Round Orb ↔ Vertical Edge Capsule",
      "cap.title": "Push Into the Bezel. Vanish Into a Whisper-Thin Capsule.",
      "cap.desc": "Auto-morphs on KWin and macOS AXFullScreen windows, or whenever you nudge the orb outward against the screen edge. Still shows time, battery/telemetry bar, and radar dots — tap or pull inward to bloom back instantly.",
      "cap.pk4": "Linux KDE Wayland (pk4) · Battery + Radar Capsule",
      "cap.mm4": "macOS Liquid Glass (mm4) · Desktop Telemetry Capsule",
      "surf.kicker": "Real Screen Recordings · macOS (mm4) & Linux Wayland (pk4)",
      "surf.title": "Five Native Surfaces. Zero Focus Steal.",
      "surf.lead": "Every demo below is a direct capture from our real NixOS KDE Plasma Wayland touchscreen laptop (pk4) and Apple M4 macOS 26/27 Liquid Glass desktop (mm4) with 18–22+ live apps running.",
      "tab.fan": "Multi-Window Radial Fan",
      "tab.cc": "Liquid Glass Control Center",
      "tab.studio": "Orb Face Studio",
      "tab.launcher": "7-Column App Launcher",
      "tab.rescue": "Clipboard & Quick Deck",
      "f1.tag": "Duo Status Orb + 2-Ring Branching Hub",
      "f1.title": "All 20+ Open Windows in One Arc — Sorted A → Z",
      "f1.desc": "One tap (or a single press-and-pull stroke) opens 5 fixed inner system hubs surrounded by concentric outer rings holding every open window across desktops — zero jitter, deterministic A→Z / Chinese Pinyin clustering, and glowing hover captions.",
      "f1.b1": "Inner Ring (Ring 0): 5 fixed system hubs — App Launcher, Control Center, Tray › / Overview, Clipboard, and Tools ›",
      "f1.b2": "Concentric Outer Rings (Ring 1..K): Auto-expands from 0 to 100+ open windows with deterministic A→Z / Pinyin order, intra-app creation order, and pinned crimson Close-Active-Window orb",
      "f1.b3": "Directional Message Radar: Crimson radar dots & dashed vector beams point straight from the orb center to notifying apps in the outer ring",
      "f1.b4": "Continuous Branching Sub-Rings: Drill smoothly into radial-spoke Tools › and Wayland Tray › rings with a golden ← backtrack hub, or pull past the outer ring to trigger screenshot",
      "f1.capMm4": "macOS (mm4) · 22+ Apps in 3 Outer Rings + Tools › Sub-Ring",
      "f1.capPk4": "Linux Wayland (pk4) · 18+ Apps + Radar Beam + Tray › Sub-Ring",
      "f1.subTools": "Tools › Spoke Sub-Ring (macOS)",
      "f1.subTray": "Wayland Tray › Sub-Ring (Linux)",
      "f2.tag": "Automatic Laptop & Desktop Telemetry Adaptation",
      "f2.title": "2026 Liquid Glass Control Center — Live-Synced With the Orb",
      "f2.desc": "Built with native macOS 26/27 NSGlassEffectView and KDE Wayland frosted glass. Drag a smoked-glass vertical slider and watch the status orb's outer telemetry arcs animate in lockstep.",
      "f2.b1": "Smart Header Pill: Laptops show Battery + Power Profile (99% ⚡ Eco); desktops automatically switch to live C 27% · M 60% CPU/Memory opening Activity Monitor / System Monitor",
      "f2.b2": "Instant Bento Toggles & Subpages: Left-orb one-tap toggle for Wi-Fi, 4G/WWAN, Hotspot, Bluetooth, and Proxy/Mihomo; tap the row body for inline drill-down menus",
      "f2.b3": "Dual Smoked-Glass Touch Sliders: Vertical Brightness + Volume sliders on laptops, or Volume + Display/Mission Control quick-tiles on desktops without hardware brightness",
      "f2.b4": "One-Tap Orb Studio & Notifications: Direct Settings orb button in header, Do Not Disturb, Lock / Power controls, Notification Center banner, and auto-hiding media bar (MPRIS / MediaRemote)",
      "f2.capPk4": "Linux Laptop (pk4) · Battery/Power Pill + Dual Brightness & Volume Sliders",
      "f2.capMm4": "macOS Desktop (mm4) · Auto CPU/RAM Pill + NSGlassEffectView",
      "f3.tag": "Single-Page Customizer · 3-View Live Preview",
      "f3.title": "Craft Your Own Watch-Grade Desktop Instrument",
      "f3.desc": "Open Orb Face Studio directly from the Control Center header or orb context menu. Customize every arc, center dial, theme, size, and opacity on one streamlined page — with instant desktop preview and Cancel rollback.",
      "f3.b1": "3-View Live Canvas: Inspect 2× annotated hero, 1:1 actual pixel size, and Vertical Edge Capsule simultaneously alongside a live hover-tooltip preview",
      "f3.b2": "4 One-Click Presets & 4 Themes: Switch instantly between Auto Adapt, Host Telemetry, Minimal Dial, and Pure Clock across Obsidian, Emerald, Ocean, and Amber",
      "f3.b3": "4 Outer Slots + 6 Center Modes: Map Battery, Memory, CPU, Brightness, Disk, Volume, Network, Day Progress, or 12-Hour Dial Ticks; center supports 24H Clock + IME flash, Date, IME, or CPU/RAM",
      "f3.b4": "High-Load & Alert Simulator: Preview amber/coral critical thresholds, green/orange camera & microphone privacy micro-dots, and directional radar alerts before saving",
      "f3.capLoop": "Live Preset Cycling · 4 Themes + High-Load Alert Simulator",
      "f3.capStill": "3-View Live Canvas · Warning/Critical + Privacy Micro-Dots",
      "f4.tag": "Centered Touch Grid · Native OS Metadata",
      "f4.title": "7-Column Categorized Launcher Built for Both Fingers & Keyboards",
      "f4.desc": "No squinting at a full-screen launchpad or tiny start menu. FloatingBall pops a centered Liquid Glass 7-column catalog with inertial touch scrolling, swipeable categories, and instant Chinese/English fuzzy search.",
      "f4.b1": "Automatic OS Categorization: Reads LSApplicationCategoryType on macOS and XDG .desktop categories on Linux into 9 clean tabs (All, Frequent, Dev, Network, Media, Office, Tools, Games, System)",
      "f4.b2": "Instant Search & Keyboard Fast-Path: Type any English or Chinese keyword; press Enter to launch the top match or Shift+Enter for a fresh window",
      "f4.b3": "Touch-Flick Inertial Scroll & Pinning: Smooth momentum scrolling vertically, category switching horizontally, right-click to pin favorites, and live running-app indicator dots",
      "f4.b4": "Clean Linux Process Isolation: Launches Linux apps inside transient systemd app.slice units so child apps stay cleanly decoupled from FloatingBall",
      "f4.capMm4": "macOS (mm4) · Category Switching + Live Search",
      "f4.capPk4": "Linux Wayland (pk4) · 102 Native .desktop Apps",
      "f5.tag": "Non-Activating Touch Rescue Surfaces",
      "f5.title": "Touch Clipboard, 58pt Quick Deck & Native Capture Bridges",
      "f5.desc": "Because every FloatingBall panel is strictly non-activating (NSWindowStyleMaskNonactivatingPanel / KeyboardInteractivityNone), tapping Paste or Close Tab acts straight on your active window without ever stealing focus.",
      "f5.b1": "Touch Clipboard: One-tap Paste to Active Window, pinned snippets (★), quick scratchpad notes, live history filter, and privacy-first memory-only bounded storage",
      "f5.b2": "Quick Deck (58pt Window Rescue): Giant finger-friendly tiles for Close Tab/Window, Minimize, Fullscreen, Next Tab, Back/Forward, Copy/Paste, Volume/Brightness, and Input Method switching",
      "f5.b3": "Zero-Bloat Native Screenshot & Recording: Bridges straight to KDE Spectacle on Linux (matching native PrtSc) and open-source macshot / Screenshot.app on macOS — no heavy bundled OCR or PipeWire stack",
      "f5.capClip": "Touch Clipboard · 1-Tap Paste Without Focus Steal",
      "f5.capDeck": "Quick Deck · 58pt Touch Window Rescue Tiles",
      "gest.kicker": "Conflict-Free Touch & Mouse Ergonomics",
      "gest.title": "Four Gestures. Zero Learning Curve.",
      "gest.lead": "Inspired by Xiaomi Mi 5 (MIUI Quick Ball) single-stroke muscle memory, refined for multi-monitor desktops where both touchscreens and mice coexist seamlessly.",
      "g1.tag": "Gesture 01",
      "g1.title": "Short Tap",
      "g1.desc": "Blooms the 5 fixed inner system hubs plus all open windows sorted A→Z across concentric outer rings. Tap any app to focus, or middle-click on PC to close instantly.",
      "g2.tag": "Gesture 02",
      "g2.title": "Press & Pull",
      "g2.desc": "Pull inward without waiting: magnetized angular highlight tracks your finger; release to execute in one stroke, return to × to cancel, or pull past the outer ring for screenshot.",
      "g3.tag": "Gesture 03",
      "g3.title": "Push to Bezel",
      "g3.desc": "Nudge the orb outward toward the screen edge to morph into a slim Vertical Edge Capsule (also triggers automatically in fullscreen video/games). Tap or pull inward to restore.",
      "g4.tag": "Gesture 04",
      "g4.title": "Hold (0.38s) & Drag",
      "g4.desc": "Hold still to pick up the orb and dock cleanly to any of the 4 screen edges across monitors with independent per-screen placement. Mouse users can also Alt/Cmd/Ctrl+Drag.",
      "arch.kicker": "Pure Native C++20 · Zero Electron",
      "arch.title": "Deep Native Integration on Every Desktop",
      "arch.lead": "No web wrappers, no heavyweight background capture daemons, and zero Dock or system-tray clutter. FloatingBall speaks directly to each OS's compositor, telemetry, and media APIs.",
      "arch.caption": "Native OS Subsystem Integration Matrix",
      "arch.thLayer": "Layer",
      "arch.rSurface": "Non-Activating Surface",
      "arch.rWindows": "Live Window & Fullscreen Bridge",
      "arch.rTelemetry": "Live Telemetry & Controls",
      "arch.rInput": "Focus-Safe Input & IME",
      "arch.rCapture": "Screenshot & Recording Bridge",
      "arch.rFootprint": "OS Footprint & IPC",
      "inst.kicker": "Open Source · GPL-3.0 · Declarative Nix Flake",
      "inst.title": "Run FloatingBall on Your Desktop",
      "inst.lead": "Reproducible Nix Flake builds with full automated headless verification (touch-ux-workflow, telemetry-orb-workflow, macos-parity-workflow) plus direct CMake builds.",
      "inst.tabCli": "CLI & Capture Setup",
      "inst.macNixDesc": "Builds the complete FloatingBall.app bundle with LSUIElement, macOS 26/27 Liquid Glass backdrop, and headless parity tests.",
      "inst.macCmakeDesc": "Keep build outputs outside the checkout and verify with the built-in ctest workflow suite.",
      "inst.linuxRunDesc": "Includes LayerShellQt overlay support, KWin 6 window bridge, NetworkManager / BlueZ / UPower / MPRIS DBus controls, and Spectacle capture bridge.",
      "inst.linuxFlakeDesc": "Pin FloatingBall directly in your NixOS / Home Manager configuration alongside your KDE Plasma Wayland desktop.",
      "inst.macshotDesc": "Enable URL Scheme in open-source macshot so FloatingBall triggers capture, recording, and scroll-capture directly (falls back to native Screenshot.app otherwise).",
      "inst.ipcDesc": "Bind hardware keys or stream decks to trigger FloatingBall surfaces cleanly via local socket IPC.",
      "inst.footLeft": "Open Source under GNU GPL-3.0 · Verified on Apple M4 (macOS 26/27) & Ryzen 7 (NixOS KDE 6 Wayland)",
      "dl.copy": "Copy",
      "dl.copied": "Copied",
      "footer.copy": "© 2026 FloatingBall · Built for Touchscreens, Reclaiming 100% of Your Screen."
    },
    "zh-CN": {
      "nav.story": "诞生初衷",
      "nav.surfaces": "实机演示",
      "nav.forkAi": "Fork 给 AI",
      "nav.gestures": "手势语法",
      "nav.arch": "原生架构",
      "nav.install": "安装构建",
      "nav.get": "立即体验",
      "nav.menu": "菜单",
      "nav.closeMenu": "关闭菜单",
      "media.zoom": "全屏放大检视",
      "video.pause": "暂停",
      "video.play": "播放",
      "video.pauseAria": "暂停演示视频",
      "video.playAria": "播放演示视频",
      "hero.badge": "纯原生 C++20 & Qt 6 · macOS 26/27 液态玻璃 · Linux KDE Wayland · GPL-3.0",
      "hero.title": "初衷，是把触摸屏用起来。\n做完发现，状态栏也能省掉了。",
      "hero.lead": "最初只是想把触摸屏真正用起来；做完发现一颗 60px 贴边悬浮球足以替代状态栏，把 100% 屏幕完整交给 App。更重要的是，每个人的桌面习惯千差万别，我很难把自己的用法硬兼容到所有人——欢迎直接 Fork 过去喂给你的 AI Agent，长出只属于你自己的悬浮球。",
      "hero.ctaDemos": "看实机循环演示",
      "hero.ctaFork": "Fork 喂给 AI Agent",
      "hero.ctaInstall": "Nix Flake / 源码构建",
      "hero.ctaGithub": "GitHub 仓库",
      "plat.mac": "macOS 26/27+（原生液态玻璃）",
      "plat.linux": "Linux KDE Plasma Wayland（LayerShell 顶层覆盖）",
      "plat.win": "Windows 触控对齐（Phase 2）",
      "hero.switchLabel": "首屏场景切换",
      "hero.modePk4Fan": "Linux · 0px 状态栏 + 多窗扇面",
      "hero.modePk4Cap": "Linux · 全屏自动收边胶囊",
      "hero.modeMm4Fan": "macOS · 液态玻璃 + 22 窗口三环扇面",
      "hero.capPk4Fan": "Linux KDE Wayland（pk4）实拍：0px 顶部状态栏、0px 底部任务栏，100% 全屏画布交给编辑器，轻点边缘一颗球直接绽放 18+ 已开应用。",
      "hero.capPk4Cap": "Linux KDE Wayland（pk4）实拍：全屏状态下自动收折为极细边缘胶囊，时间、电量与未读雷达微点清晰可见，不遮挡一行正文。",
      "hero.capMm4Fan": "macOS 26/27 液态玻璃（mm4）实拍：22+ 已开应用按 A→Z / 拼音确定性聚类铺满三层同心外环，悬停即时弹出光晕标题胶囊。",
      "m1.label": "状态栏像素占用",
      "m1.sub": "把 100% 屏幕区域完整交还给 App",
      "m2.label": "按住 · 划出 · 松手",
      "m2.sub": "MIUI 小米 5 悬浮球一划直达 · 绝不抢焦点",
      "m3.label": "同心多窗外环容量",
      "m3.sub": "0 到 100+ 窗口自动扩环 · A→Z / 拼音排序",
      "m4.label": "Dock 与托盘残留",
      "m4.sub": "LSUIElement 与 LayerOverlay · 单实例 IPC",
      "story.kicker": "从触控痛点到满屏革命",
      "story.title": "始于把触摸屏用起来，成于彻底解放整块屏幕。",
      "story.lead": "传统桌面顶栏和任务栏常年霸占上下宝贵像素，在触摸屏上又细又远、极难单手点按。FloatingBall 把整套系统状态与调度能力浓缩进一颗 60px 贴边仪表球，需要时一划即达，不用时缩进边框。",
      "s1.title": "把触摸屏真正用起来",
      "s1.desc": "无论是在 Linux 触控二合一上窝着看文档，还是在 macOS 触控屏上随手点按，极小的关闭红叉、屏幕顶端的菜单栏和细长任务栏都极反直觉。把一颗贴边悬浮球放在拇指自然落点，切窗口、调音量亮度、粘贴、截屏全部单手一划完成。",
      "s2.title": "一颗 60px 球装下整条状态栏",
      "s2.desc": "球心双行 24H 时钟在打字切输入法时瞬闪「双 / EN」；外圈四槽在笔记本上自动显示电量 + 亮度，在 Mac mini 等主机上自动切换为 Mach /proc 实时内存 + CPU + 磁盘占用，并集成 Wi-Fi 五点、麦克风/摄像头隐私微点与未读消息方向雷达红点。",
      "s3.title": "让屏幕区域 100% 交给 App",
      "s3.desc": "当你发现切窗、托盘、控制中心、应用启动器和未读提醒全都能在一颗球里一气呵成后，顶栏、底栏与 Dock 都可以彻底隐藏。全屏看片、写代码或玩游戏时，它还会自动收成极细竖向边缘胶囊，或随手往边框一推立刻隐身。",
      "s4.title": "Fork 过去喂给 AI Agent 自己魔改",
      "s4.desc": "桌面效率工具极度私人化，作者自己的代理开关、快捷键和扇区排列很难兼容所有人。FloatingBall 已经把最难啃的跨平台原生底层与无头测试铺好，直接 Fork 交给你的 AI 编程 Agent，几分钟就能改成 100% 贴合你习惯的专属悬浮球。",
      "fork.kicker": "生而为 Fork · AI Agent 友好的原生底座",
      "fork.title": "不必迁就我的用法。直接 Fork 喂给你的 AI Agent。",
      "fork.lead": "一颗顺手的桌面悬浮球天然带有强烈的个人习惯——比如我用 Mihomo、KDE Wayland、双拼输入法和 macshot，你大概率有完全不同的工具链。与其为了兼容所有人把软件堆成设置迷宫，不如把这个原生底座直接交给你和你的 AI Agent（Claude Code、Codex、Antigravity、Cursor）自由定制。",
      "fr1.tag": "最硬的底层已打通",
      "fr1.title": "省去 AI 最头疼的 80% 原生踩坑",
      "fr1.desc": "macOS 非激活 NSPanel + NSGlassEffectView 液态玻璃、Wayland LayerShellQt 顶层覆盖、KWin 6 窗口桥接、Mach /proc 实时遥测与单实例 IPC 全部已稳定跑通。",
      "fr2.tag": "闭环自动化验收",
      "fr2.title": "自带无头回归测试与 Nix Flake",
      "fr2.desc": "你的 AI Agent 改完按钮、表盘或手势后，可以直接跑内置 ctest（touch-ux、telemetry-orb、macos-parity）和 nix build 自动验证，改得大胆又不怕改坏。",
      "fr3.tag": "GPL-3.0 零锁定",
      "fr3.title": "每一颗按钮和弧线都完全属于你",
      "fr3.desc": "把 Mihomo 换成 Tailscale / WireGuard，把快捷甲板换成你最常用的脚本、音频切换或 Obsidian 速记，甚至扩展到 Hyprland 或 Windows——你的 Fork 你做主。",
      "fork.promptsTitle": "拿去直接喂给你的 AI Agent 的定制提示词示例",
      "fork.ctaBtn": "去 GitHub Fork 仓库",
      "p1.tag": "魔改控制中心",
      "p1.prompt": "帮我修改 FloatingBall：把 SystemPopover 里的 Mihomo 行换成 Tailscale 出口节点开关（调用 tailscale status --json），保持一致的液态玻璃 Bento 风格，改完跑 ctest 验收。",
      "p2.tag": "定制表盘仪表",
      "p2.prompt": "在 StatusOrbRenderer 和 OrbFaceStudio 新增一个 MetricSlot::Pomodoro 番茄钟外弧和一键预设，顶部弧线倒计时 25 分钟并在结束时闪烁翡翠绿提示，跑 telemetry-orb-workflow 验证。",
      "p3.tag": "重做快捷甲板",
      "p3.prompt": "按我的习惯重排 QuickDeck 按钮：加入一键切换音频输出设备、唤起 Obsidian 速记，以及 AeroSpace / KWin 左右切换工作区，保持 58pt 触控大砖块与绝不抢焦点特性。",
      "cap.tag": "实机录屏 · 圆形状态球 ↔ 竖向边缘胶囊",
      "cap.title": "往屏幕边框一推，立刻收成极细胶囊。",
      "cap.desc": "KWin 与 macOS AXFullScreen 全屏窗口下自动变形为贴边竖向胶囊，也可随时手动推向屏幕边缘收起；依然保留时间、电量/遥测条与雷达提醒，轻点或向内轻拉即刻还原满圆。",
      "cap.pk4": "Linux KDE Wayland（pk4）· 电量 + 雷达胶囊变形",
      "cap.mm4": "macOS 液态玻璃（mm4）· 桌面遥测胶囊变形",
      "surf.kicker": "双平台 60fps 真机实录 · macOS（mm4）& Linux Wayland（pk4）",
      "surf.title": "五大原生液态玻璃面板，全程不抢当前焦点。",
      "surf.lead": "以下全部循环动图与高清图均在真实 NixOS KDE Plasma Wayland 触控本（pk4）与 Apple M4 macOS 26/27（mm4）同时开启 18–22+ 应用状态下直接区域录制。",
      "tab.fan": "多窗径向扇面",
      "tab.cc": "液态玻璃控制中心",
      "tab.studio": "悬浮球表盘工作室",
      "tab.launcher": "7 列应用启动器",
      "tab.rescue": "触控剪贴板与甲板",
      "f1.tag": "双核状态球 + 二级分支辐射环",
      "f1.title": "20+ 已开窗口一扇展开，A → Z / 拼音确定性排序",
      "f1.desc": "轻点（或直接按住往内一拉）瞬间展开 5 枚固定内环系统枢纽与多层同心窗口外环；跨 macOS 与 Linux 严格一致的 A→Z / 拼音应用聚类、悬停光晕全称提示与单手直达。",
      "f1.b1": "内环固定 5 大枢纽：应用启动器、系统控制中心、托盘 › / 多任务全览、触控剪贴板、常用触控工具 ›",
      "f1.b2": "外环同心自动扩展：从 0 到 100+ 已开窗口自动铺环，保留同应用创建顺序，尾端固定红色一键关闭当前窗口按钮，PC 鼠标中键也可秒关任意窗口",
      "f1.b3": "未读消息方向雷达：球体边缘红点与展开后的红色虚线光束直指外环有新消息的应用窗口，一眼锁定提醒来源",
      "f1.b4": "连续钻取辐射子环：轻点或滑入「工具 ›」「托盘 ›」展开星状子环，金色「←」枢纽一键回退；划出外环外松手直接呼出系统截屏",
      "f1.capMm4": "macOS（mm4）· 22+ 窗口三外环 + 工具辐射子环",
      "f1.capPk4": "Linux Wayland（pk4）· 18+ 窗口 + 雷达连线 + 托盘子环",
      "f1.subTools": "工具 › 辐射子环（macOS）",
      "f1.subTray": "Wayland 托盘 › 辐射子环（Linux）",
      "f2.tag": "笔记本 / 台式主机全自动遥测适配",
      "f2.title": "2026 液态玻璃控制中心，滑块实时联动悬浮球外弧",
      "f2.desc": "macOS 原生 NSGlassEffectView 液态玻璃材质与 Linux KDE Wayland 磨砂玻璃统一视觉语言。拖动手感顺滑的竖向磨砂滑块，身旁悬浮球的外圈弧度同步实时起落。",
      "f2.b1": "智能顶栏状态胶囊：笔记本显示电量 + 功耗模式（99% ⚡ 节能）；无电池的桌面主机自动切换为 C 27% · M 60% 遥测胶囊，点击直达活动监视器 / 系统监视器",
      "f2.b2": "Bento 左侧圆球秒切 + 内联子页：Wi-Fi、4G 移动网络、个人热点、蓝牙、Mihomo 代理左侧图标一键开关，点击右侧行身展开内联子页",
      "f2.b3": "双竖向磨砂玻璃触控滑块：笔记本提供亮度 + 音量双滑块；无硬件亮度传感器的外接屏主机自动切换为音量滑块 + 调度/显示快捷砖",
      "f2.b4": "直达表盘设置与通知中心：顶栏自带悬浮球设置入口、勿扰模式、锁屏/电源控制、未读通知横幅以及自动显隐媒体播放条（MPRIS / MediaRemote）",
      "f2.capPk4": "Linux 触控本（pk4）· 电量功耗胶囊 + 亮度/音量双滑块联动",
      "f2.capMm4": "macOS 主机（mm4）· 自动 CPU/内存胶囊 + 原生液态玻璃",
      "f3.tag": "单页表盘自定义 · 三视图实时联动预览",
      "f3.title": "像定制机械/智能表盘一样，雕琢你的桌面状态球",
      "f3.desc": "从控制中心顶栏或右键菜单一键打开「悬浮球设置」，单页即可完成四向槽位、中央表盘、配色、尺寸与透明度定制，同步预览真机桌面效果且支持「取消」完整回滚。",
      "f3.b1": "三视图实时画布：同屏对比 2× 标注大图、1:1 真实像素大小与竖向边缘胶囊，下方实时同步完整悬停提示文案",
      "f3.b2": "4 套一键预设 × 4 种表盘配色：秒切「自动适配」「主机遥测」「极简表盘」「纯净时钟」，覆盖黑曜冰白、翡翠、深海冰蓝、琥珀暖光",
      "f3.b3": "四向遥测槽位 + 6 种中心模式：自由组合电量、内存、CPU、亮度、磁盘、音量、网络、日进度或 12 点表盘刻度；中心支持双行时钟闪显输入法、日期、常驻输入法或 CPU/RAM 数值",
      "f3.b4": "满载与提醒态模拟器：一键预览高负载琥珀/珊瑚警戒色、绿/橙摄像头与麦克风隐私微点以及方向雷达红点效果",
      "f3.capLoop": "4 套一键预设切换 + 满载与隐私提醒模拟器实录",
      "f3.capStill": "三视图画布 · 警戒阈值 + 隐私微点 + 雷达红点",
      "f4.tag": "居中 7 列触控网格 · 原生系统应用元数据",
      "f4.title": "7 列分类应用启动器，触屏滑动与键盘回车同样顺手",
      "f4.desc": "告别占满整屏的传统启动台或层层折叠的开始菜单。居中弹出的液态玻璃 7 列应用库支持触控惯性滑动、横向分类切换与中英文关键词毫秒级过滤。",
      "f4.b1": "原生应用自动归类：macOS 自动读取 LSApplicationCategoryType、Linux 自动解析 .desktop 分类，整理为全部/常用/开发/网络/影音/办公/工具/游戏/系统 9 大分类",
      "f4.b2": "实时过滤 + 键盘快车道：输入中英文或拼音即刻筛选，Enter 秒开首项，Shift+Enter 新建独立窗口",
      "f4.b3": "惯性触控滚动与置顶：纵向丝滑惯性滑动、横向快切分类、右键一键置顶常用 App，并带实时运行状态小圆点",
      "f4.b4": "Linux 干净进程隔离：启动的每个 Linux 应用运行在独立 transient systemd app.slice 单元中，互不牵连",
      "f4.capMm4": "macOS（mm4）· 分类秒切 + 实时关键词过滤",
      "f4.capPk4": "Linux Wayland（pk4）· 102 个原生 .desktop 应用网格",
      "f5.tag": "永不抢占焦点的触控救援面板",
      "f5.title": "触控剪贴板、58pt 快捷甲板与零冗余原生截录屏桥接",
      "f5.desc": "所有浮层均采用严格非激活原生窗口（NSWindowStyleMaskNonactivatingPanel / KeyboardInteractivityNone），无论一键粘贴还是关闭标签页，全部直接作用于你正在编辑的目标窗口。",
      "f5.b1": "触控剪贴板：大尺寸蓝键一键「粘贴到当前窗口」、支持 ★ 置顶常用片段、随手 + 速记、历史筛选，且仅驻留受限内存保护隐私",
      "f5.b2": "触控快捷甲板（58pt 大砖块）：专为手指救援桌面极小窗口控件——关闭标签/窗、最小化、全屏/最大化、切标签页、前进后退、复制粘贴、切输入法一触即达",
      "f5.b3": "零臃肿原生截屏与录屏桥接：不内置笨重的录屏与 OCR 依赖，Linux 直接桥接 KDE Spectacle（与系统 PrtSc 一致），macOS 直连开源 macshot 并优雅回退系统截屏",
      "f5.capClip": "触控剪贴板 · 不丢焦点一键粘贴 + ★ 置顶",
      "f5.capDeck": "触控快捷甲板 · 58pt 窗口与标签救援大按钮",
      "gest.kicker": "零冲突的触屏 + 鼠标混合交互语法",
      "gest.title": "四招手势，一分钟形成肌肉记忆。",
      "gest.lead": "融合小米 5 MIUI 悬浮球单划直达基因，并针对多屏混合 DPI 桌面环境彻底消除触控误触与鼠标操作冲突。",
      "g1.tag": "手势 01",
      "g1.title": "轻点展开",
      "g1.desc": "展开 5 枚固定内环系统枢纽与全部已开窗口同心外环（按 A→Z / 拼音排序）；点选即切窗，PC 鼠标中键直接关闭该窗口。",
      "g2.tag": "手势 02",
      "g2.title": "按住即拉 · 一划直达",
      "g2.desc": "无需等待长按，向内直接拉出即刻亮起磁吸扇区，松手即执行；退回圆心 × 取消，拉出最外环外松手直接触发系统区域截图。",
      "g3.tag": "手势 03",
      "g3.title": "外推贴边收成胶囊",
      "g3.desc": "向屏幕边框轻推即可收折成极细竖向边缘胶囊（全屏看视频/打游戏时也会自动收起）；轻点或向内一拉瞬间恢复满圆。",
      "g4.tag": "手势 04",
      "g4.title": "原地按住 0.38s 拖动",
      "g4.desc": "原地稍停即可拎起悬浮球，跨多块屏幕自由摆放到任意四条边缘并独立记忆位置；鼠标用户也可直接 Alt/Cmd/Ctrl+拖动。",
      "arch.kicker": "纯原生 C++20 · 零 Electron 包装",
      "arch.title": "直连系统底层的跨平台原生工程",
      "arch.lead": "拒绝网页壳与常驻重型多媒体进程，不占用 Dock、不放系统托盘图标；直接调用各桌面平台最原生的合成器、硬件遥测与媒体控制接口。",
      "arch.caption": "多平台原生子系统集成对照表",
      "arch.thLayer": "底层模块",
      "arch.rSurface": "非激活顶层浮窗",
      "arch.rWindows": "实时窗口与全屏桥接",
      "arch.rTelemetry": "实时系统遥测与控制",
      "arch.rInput": "免焦点输入与输入法闪显",
      "arch.rCapture": "截屏与录屏原生桥接",
      "arch.rFootprint": "系统占用与单实例 IPC",
      "inst.kicker": "开源 GPL-3.0 · 声明式 Nix Flake",
      "inst.title": "在你的桌面上运行 FloatingBall",
      "inst.lead": "提供可复现的 Nix Flake 构建（内置 touch-ux、telemetry-orb、macos-parity 无头自动化验收套件）与标准 CMake 本地编译。",
      "inst.tabCli": "CLI 与截屏桥接",
      "inst.macNixDesc": "一键构建完整 FloatingBall.app（含 LSUIElement、macOS 26/27 液态玻璃材质与自动化验收测试）。",
      "inst.macCmakeDesc": "将构建目录放在源码仓外，编译完成后直接运行内置 ctest 套件校验。",
      "inst.linuxRunDesc": "开箱即含 LayerShellQt 顶层覆盖、KWin 6 实时窗口桥接、NetworkManager / BlueZ / UPower / MPRIS 控制与 Spectacle 截录屏桥接。",
      "inst.linuxFlakeDesc": "在你的 NixOS / Home Manager flake.nix 中声明式引入 FloatingBall，与 KDE Plasma Wayland 桌面无缝协作。",
      "inst.macshotDesc": "在开源 macshot 中开启 URL Scheme 后，悬浮球可直接一键调起截图、录屏与长截图（未安装时自动回退 macOS 原生截屏）。",
      "inst.ipcDesc": "可将快捷键或外设按键绑定至 CLI 参数，通过本地 Socket IPC 秒开对应浮层而不重复启动进程。",
      "inst.footLeft": "基于 GNU GPL-3.0 开源 · 已在 Apple M4（macOS 26/27）与 Ryzen 7（NixOS KDE 6 Wayland）实机验证",
      "dl.copy": "复制",
      "dl.copied": "已复制",
      "footer.copy": "© 2026 FloatingBall · 始于把触摸屏用起来，把 100% 屏幕交给 App。"
    }
  };

  function pickLocale(tag) {
    if (!tag) return "en";
    var low = tag.toLowerCase();
    if (low.indexOf("zh") === 0) return "zh-CN";
    return "en";
  }

  function applyLang(lang) {
    if (SUPPORTED.indexOf(lang) < 0) lang = "en";
    document.documentElement.lang = lang;
    var dict = I18N[lang] || I18N.en;

    var nodes = document.querySelectorAll("[data-i18n]");
    for (var i = 0; i < nodes.length; i++) {
      var key = nodes[i].getAttribute("data-i18n");
      var val = dict[key];
      if (!val) continue;
      if (key === "hero.title") {
        nodes[i].innerHTML = val.replace(/\n/g, "<br />");
      } else {
        nodes[i].textContent = val;
      }
    }

    var ariaNodes = document.querySelectorAll("[data-i18n-aria]");
    for (var j = 0; j < ariaNodes.length; j++) {
      var ariaKey = ariaNodes[j].getAttribute("data-i18n-aria");
      if (dict[ariaKey]) ariaNodes[j].setAttribute("aria-label", dict[ariaKey]);
    }

    // Sync active Hero stage caption + lightbox caption + video toggle labels
    var activeHeroBtn = document.querySelector(".hero-mode-btn.is-active");
    if (activeHeroBtn) {
      var capKey = activeHeroBtn.getAttribute("data-hero-caption-key");
      var capText = capKey && dict[capKey] ? dict[capKey] : "";
      var capEl = document.getElementById("heroCaptionLine");
      var lbBtn = document.getElementById("heroLightboxBtn");
      if (capEl && capText) capEl.textContent = capText;
      if (lbBtn && capText) lbBtn.setAttribute("data-caption", capText);
    }

    document.querySelectorAll("[data-video-toggle]").forEach(function (btn) {
      var frame = btn.closest(".video-frame");
      var video = frame ? frame.querySelector("video") : null;
      var paused = video ? video.paused : false;
      btn.textContent = paused ? (dict["video.play"] || "Play") : (dict["video.pause"] || "Pause");
      btn.setAttribute("aria-label", paused ? (dict["video.playAria"] || "Play demo video") : (dict["video.pauseAria"] || "Pause demo video"));
    });

    var picker = document.getElementById("langPicker");
    if (picker && picker.value !== lang) picker.value = lang;
  }

  window.FloatingBallI18n = {
    getDict: function () {
      var lang = document.documentElement.lang || "en";
      return I18N[lang] || I18N.en;
    },
    applyLang: applyLang
  };

  var savedLang = null;
  try { savedLang = localStorage.getItem(LANG_KEY); } catch (e) {}
  applyLang(SUPPORTED.indexOf(savedLang) >= 0 ? savedLang : pickLocale(navigator.language));

  var langPicker = document.getElementById("langPicker");
  if (langPicker) {
    langPicker.addEventListener("change", function () {
      applyLang(langPicker.value);
      try { localStorage.setItem(LANG_KEY, langPicker.value); } catch (e) {}
    });
  }
})();
