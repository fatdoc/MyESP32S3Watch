<template>
  <view class="page-pad">
    <!-- 双硬件在线与自检 -->
    <view class="card">
      <view class="card-hd">
        <text class="card-title">双硬件状态与自检</text>
        <text class="tag tag-blue" @tap="onGatewaySelfTest">网关声光自检</text>
      </view>
      <view v-for="dev in devices" :key="dev.dev_id" class="dev-box">
        <view class="dev-top">
          <text class="dev-name">{{ dev.dev_type === 'watch' ? '⌚' : '🚨' }} {{ dev.name }}</text>
          <text :class="['tag', dev.online ? 'tag-ok' : 'tag-warn']">{{ dev.online ? '在线' : '离线/待连' }}</text>
        </view>
        <text class="dev-meta">ID: {{ dev.dev_id }} · 固件 v{{ dev.fw_version }} · 电量 {{ dev.battery }}%</text>
        <view class="sensor-row">
          <text v-for="(ok, sname) in dev.sensors || {}" :key="sname" :class="['tag', ok ? 'tag-ok' : 'tag-err']" style="margin-right:8rpx;margin-bottom:8rpx;">
            {{ sname }}:{{ ok ? '正常' : '异常' }}
          </text>
        </view>
      </view>
    </view>

    <!-- 家属远程关怀文字 -->
    <view class="card">
      <view class="card-hd">
        <text class="card-title">💬 推送关怀提醒到腕表</text>
      </view>
      <input v-model="careMsg" class="u-input" placeholder="例如：爷爷记得按时吃降压药" placeholder-style="color:#64748b" />
      <view class="u-btn u-btn-primary" style="margin-top:16rpx;" @tap="onPushMsg">立即推送到腕表屏幕</view>
    </view>

    <!-- 报警阈值下发 -->
    <view class="card">
      <view class="card-hd">
        <text class="card-title">⚙️ 预警阈值设置</text>
      </view>
      <view class="input-pair">
        <view class="ip-col">
          <text class="ip-lbl">心率上限 (BPM)</text>
          <input v-model="hrHigh" type="number" class="u-input" />
        </view>
        <view class="ip-col">
          <text class="ip-lbl">血氧下限 (%)</text>
          <input v-model="spo2Low" type="number" class="u-input" />
        </view>
      </view>
      <view class="u-btn" style="margin-top:16rpx;" @tap="onSaveThresholds">保存并下发到腕表</view>
    </view>

    <!-- 局域网后端地址配置 -->
    <view class="card">
      <view class="card-hd">
        <text class="card-title">🌐 局域网 FastAPI 后端地址</text>
        <text class="card-sub">真机联调改电脑 IP</text>
      </view>
      <input v-model="apiBaseInput" class="u-input" placeholder="http://192.168.1.100:8099" placeholder-style="color:#64748b" />
      <view class="btn-row" style="margin-top:16rpx;">
        <view class="u-btn u-btn-primary" @tap="onSaveApiBase">保存并重连</view>
        <view class="u-btn" @tap="onTestHealth">测试连通性</view>
      </view>
    </view>
  </view>
</template>

<script setup>
import { onMounted, ref } from 'vue'
import { api, DEFAULT_GATEWAY_ID, DEFAULT_WATCH_ID, getApiBase, setApiBase } from '../../utils/api.js'

const devices = ref([])
const careMsg = ref('')
const hrHigh = ref('120')
const spo2Low = ref('92')
const apiBaseInput = ref(getApiBase())

async function loadDevices() {
  try {
    const res = await api.devices()
    devices.value = res.devices || []
    const w = devices.value.find(d => d.dev_type === 'watch')
    if (w?.thresholds) {
      if (w.thresholds.hr_high) hrHigh.value = String(w.thresholds.hr_high)
      if (w.thresholds.spo2_low) spo2Low.value = String(w.thresholds.spo2_low)
    }
  } catch (e) {
    uni.showToast({ title: e.message, icon: 'none' })
  }
}

async function onPushMsg() {
  if (!careMsg.value.trim()) return uni.showToast({ title: '请输入提醒内容', icon: 'none' })
  try {
    await api.sendCmd(DEFAULT_WATCH_ID, 'push_msg', { message: careMsg.value.trim() })
    careMsg.value = ''
    uni.showToast({ title: '已推送至腕表', icon: 'success' })
  } catch (e) {
    uni.showToast({ title: e.message, icon: 'none' })
  }
}

async function onSaveThresholds() {
  try {
    await api.sendCmd(DEFAULT_WATCH_ID, 'set_threshold', {
      hr_high: Number(hrHigh.value) || 120,
      spo2_low: Number(spo2Low.value) || 92
    })
    uni.showToast({ title: '阈值已下发', icon: 'success' })
    loadDevices()
  } catch (e) {
    uni.showToast({ title: e.message, icon: 'none' })
  }
}

async function onGatewaySelfTest() {
  try {
    await api.sendCmd(DEFAULT_GATEWAY_ID, 'self_test', { text: 'APP 远程声光自检' })
    uni.showToast({ title: '已下发网关自检指令', icon: 'success' })
  } catch (e) {
    uni.showToast({ title: e.message, icon: 'none' })
  }
}

function onSaveApiBase() {
  const saved = setApiBase(apiBaseInput.value)
  apiBaseInput.value = saved
  uni.showToast({ title: '后端地址已更新', icon: 'success' })
  loadDevices()
}

async function onTestHealth() {
  try {
    const h = await api.health()
    uni.showToast({ title: `连通正常 (MQTT:${h.mqtt_connected ? '已连' : '待启动'})`, icon: 'none' })
  } catch (e) {
    uni.showToast({ title: '连接失败，请核对 IP 和端口', icon: 'none' })
  }
}

onMounted(loadDevices)
</script>

<style scoped>
.dev-box {
  background-color: #192540;
  border: 1px solid #263554;
  border-radius: 16rpx;
  padding: 20rpx;
  margin-bottom: 16rpx;
}
.dev-top {
  display: flex;
  justify-content: space-between;
  align-items: center;
}
.dev-name {
  font-size: 28rpx;
  font-weight: 700;
  color: #ffffff;
}
.dev-meta {
  display: block;
  font-size: 22rpx;
  color: #94a3b8;
  margin: 8rpx 0 12rpx;
}
.sensor-row {
  display: flex;
  flex-wrap: wrap;
}
.u-input {
  background-color: #0d1526;
  border: 1px solid #334155;
  border-radius: 14rpx;
  height: 76rpx;
  padding: 0 20rpx;
  font-size: 26rpx;
  color: #ffffff;
  box-sizing: border-box;
}
.input-pair {
  display: flex;
  gap: 16rpx;
}
.ip-col {
  flex: 1;
}
.ip-lbl {
  display: block;
  font-size: 22rpx;
  color: #94a3b8;
  margin-bottom: 8rpx;
}
</style>
