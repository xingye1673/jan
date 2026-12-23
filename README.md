# TrafficMonitor oMLX Monitor v0.1.0

临时开发分支，与 Jan 本体无关。

## 安装

1. 使用 TrafficMonitor V1.86 **x64**。关闭 TrafficMonitor。
2. 将 `TrafficMonitor-oMLX.dll` 放到 TrafficMonitor.exe 同级的 `plugins` 文件夹，重新打开程序。
3. 右键任务栏显示区域 → 其他功能 / 插件管理 → oMLX Monitor → 选项。也可双击已显示的插件项打开设置。
4. 在任务栏显示项目中启用 oMLX Monitor。输入 Mac 上 oMLX 服务器的可访问地址，例如 `http://192.168.1.10:8000`（也接受末尾 /v1）和 API Key。主 Key 可获取实时活动接口，子 Key 仅有基础统计。支持 HTTPS；不要把明文 HTTP 的 Key 传输到不可信网络。

## 面板

第一行显示服务器与模型（优先正在活动的模型）、活跃和排队数量。第二行 P / D 为实时 prefill / decode tokens/s（多请求合计）；无实时请求显示 —，只有基础 API 可用时明确标记均速。缓存百分比优先服务器明确提供的实时 cached_tokens，否则最近一次完成请求统计增量，再否则当前服务会话累计。它不是 GPU/SSD 缓存容量。悬停显示精确状态和最多 12 个活动请求的明细。

只轮询 oMLX 的 /api/status 与 /admin/api/activity，不访问 Splash、不触发推理、不修改服务器。默认每 1000ms，范围 500–30000ms；网络请求在后台进行。不跟随 HTTP 跳转，不忽略 TLS 验证，不记录 Key。使用 Windows DPAPI 在 %LOCALAPPDATA%\TrafficMonitor-oMLX\settings.json 保存 Key。宽度默认 410px (96 DPI)。主程序可能需要重启才重新计算宽度。

## 验证

CI 由 MSVC x64 构建，静态 C 运行时。使用模拟 JSON 测试统计解析，并通过真实 DLL 导出调用、模拟 HTTP API、GDI 渲染进行冒烟测试。预览示例为模拟数据，并非真实 oMLX 服务器实测。首次用户测试需要实际 TrafficMonitor 和 oMLX。

TrafficMonitor 插件接口版权及许可证见 THIRD_PARTY-TrafficMonitor.txt。nlohmann/json 许可证见 THIRD_PARTY-json.txt。
