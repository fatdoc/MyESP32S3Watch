# 颐护智联 · Uni-app 移动端工程 (`app-uniapp/`)

基于 **Uni-app + Vue 3** 构建的家属照护端 APP，直接对接 `backend/` 的 FastAPI 服务（REST + WebSocket），支持打包 **Android APK / H5 / 小程序**。

## 1. 页面功能一览
- **守护 (`pages/index/index.vue`)**：实时体征 6 宫格、紧急疑似跌倒红色告警卡片与一键消警、演练疑似跌倒闭环、今日 AI 摘要。
- **告警闭环 (`pages/events/events.vue`)**：按状态筛选工单、查看家庭网关回执与完整时间线、一键流转「已联系 / 已处理并消警 / 误报取消」。
- **AI 报告 (`pages/report/report.vue`)**：心率趋势图 + 个人 7 天基线区间、一键切换日报/周报与非医疗免责声明。
- **设备关怀 (`pages/devices/devices.vue`)**：腕表与家庭网关双设备在线/传感器自检、大字关怀文字推送、阈值下发、网关自检、**以及随时修改局域网后端 IP 地址**。

## 2. 使用 HBuilderX 运行与打包 APK（最推荐）
1. 打开 **HBuilderX** → 文件 → 导入 → 从本地目录导入 → 选择本目录 `app-uniapp/`。
2. 确保本地 FastAPI 后端已启动（`PYTHONPATH=backend python3 backend/app.py`，默认端口 `8099`）。
3. **运行调试**：
   - 运行到浏览器：点击菜单「运行 → 运行到浏览器 → Chrome」；
   - 运行到安卓真机：手机与电脑连同一 Wi-Fi，USB 调试连上后点「运行 → 运行到手机或模拟器」，进入 APP 的 **「设备关怀」** Tab，将后端地址改为 `http://<你电脑局域网IP>:8099` 并点击「保存并重连」。
4. **打包正式 Android APK**：点击菜单「发行 → 原生 App-云打包」即可一键生成安装包。

## 3. 使用 CLI 命令行开发（可选）
```bash
cd app-uniapp
npm install
npm run dev:h5
```
