# TrafficMonitor oMLX Monitor v0.2.0 (x64)

## 更新安装

退出 TrafficMonitor，替换 plugins 目录的 TrafficMonitor-oMLX.dll，再重启。兼容 V1.86 x64。原地址、API Key 和宽度设置保持不变。首次安装则在插件管理设置地址和主 API Key、启用项目。

## 新版显示

- 以一个当前请求为中心；无固定 oMLX 字样或会话累计统计。
- 模型名和当前模型的请求序号、P(预填充)、D(输出)、Q(排队) 数量；+nM 表示其他活跃模型。
- 预填充：处理比例、进度条、速率、ETA。生成：当前输出速率、已输出 token。只显示当前请求的已知缓存命中率；API 未返回时隐藏。相同请求 ID 从 P 进入 D 时保留已采集的精确缓存值。
- 检测到新请求自动切换（依据轮询所见的新 ID，若一次发现多个，优先最近开始的）。原请求完成则切换剩余项；无任务显示空闲。默认 3 秒轮播全部活动请求；设置为 0 关闭自动轮播，但新请求仍优先。滚轮手动切换，悬停看明细。任务比轮询间隔更短时可能不被捕获。
- 双击打开配置，刷新间隔 500–30000ms，轮播间隔 0–60 秒。默认宽 380px；旧设置保留。仅请求 oMLX /api/status 和 /admin/api/activity，不触发推理；不访问 Splash。
- Key 使用 DPAPI 本地加密。主 Key 获取实时数据；子 Key 仅显示基础状态和活跃/排队数量。

预览图片为 CI 用模拟数据的 GDI 渲染。测试覆盖缓存传递、切换模型、轮播间隔、手动切换、请求完成、缺失字段、Windows DLL 加载及模拟 HTTP。实际任务栏显示以用户安装试用为准。

TrafficMonitor 插件接口版权及许可证见 THIRD_PARTY-TrafficMonitor.txt。nlohmann/json 许可证见 THIRD_PARTY-json.txt。
