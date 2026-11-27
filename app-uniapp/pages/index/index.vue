<template>
  <view class="page-pad">
    <!-- 顶部守护状态栏 -->
    <view class="hero-card">
      <view class="hero-top">
        <view>
          <text class="hero-name">{{ watch?.elder_name || '张爷爷 (74岁·独居)' }}</text>
          <text class="hero-sub">腕表 {{ watch?.dev_id || 'ESP32S3Watch' }} · 电量 {{ watch?.battery ?? '--' }}%</text>
        </view>
        <view class="pill-col">
          <text :class="['tag', wsConnected ? 'tag-ok' : 'tag-err']">{{ wsConnected ? '实时已连' : '重连中' }}</text>
          <text :class="['tag', mqttConnected ? 'tag-ok' : 'tag-warn']" style="margin-top:8rpx;">{{ mqttConnected ? 'EMQX 在线' : 'EMQX 待部署' }}</text>
        </view>
      </view>
      <view class="hero-actions">
        <view class="u-btn u-btn-danger" @tap="onSimulateFall">🚨 演练疑似跌倒闭环</view>
        <view class="u-btn" @tap="loadData">🔄 刷新数据</view>
      </view>
    </view>

    <!-- 紧急告警横幅 -->
    <view v-if="activeEvent" class="alert-card">
      <view class="card-hd" style="margin-bottom:12rpx;">
        <text class="alert-title">🚨 紧急预警：{{ activeEvent.event_type === 'fall_suspected' ? '疑似跌倒' : activeEvent.event_type }}</text>
        <text class="tag tag-ok">网关:{{ ackText(activeEvent.gateway_ack) }}</text>
      </view>
      <text class="alert-desc">{{ activeEvent.summary }}</text>
      <view class="btn-row" style="margin-top:18rpx;">
        <view class="u-btn u-btn-primary" @tap="handleEvent('contacted')">📞 已联系</view>
        <view class="u-btn u-btn-green" @tap="handleEvent('resolved')">✅ 已处理并消警</view>
      </view>
    </view>

    <!-- 实时体征六宫格 -->
    <view class="card">
      <view class="card-hd">
        <text class="card-title">实时体征观测</text>
        <text class="card-sub">{{ lastSeenText }}</text>
      </view>
      <view class="metric-grid">
        <view class="m-item">
          <text class="m-lbl">心率 · MAX30102</text>
          <view class="m-val-row"><text class="m-val">{{ latest.heart_rate ?? '--' }}</text><text class="m-unit">BPM</text></view>
        </view>
        <view class="m-item">
          <text class="m-lbl">血氧 · MAX30102</text>
          <view class="m-val-row"><text class="m-val">{{ latest.spo2 ?? '--' }}</text><text class="m-unit">%</text></view>
        </view>
        <view class="m-item">
          <text class="m-lbl">体表温度 · AHT20</text>
          <view class="m-val-row"><text class="m-val">{{ latest.body_temp != null ? Number(latest.body_temp).toFixed(1) : '--' }}</text><text class="m-unit">℃</text></view>
        </view>
        <view class="m-item">
          <text class="m-lbl">今日步数 · MPU6050</text>
          <view class="m-val-row"><text class="m-val">{{ latest.step_count ?? '--' }}</text><text class="m-unit">步</text></view>
        </view>
        <view class="m-item">
          <text class="m-lbl">深睡 / 总睡眠</text>
          <view class="m-val-row"><text class="m-val">{{ latest.deep_sleep_minutes ?? '--' }}/{{ latest.sleep_minutes ?? '--' }}</text><text class="m-unit">m</text></view>
        </view>
        <view class="m-item">
          <text class="m-lbl">体表湿度 · AHT20</text>
          <view class="m-val-row"><text class="m-val">{{ latest.body_humidity != null ? Number(latest.body_humidity).toFixed(0) : '--' }}</text><text class="m-unit">%RH</text></view>
        </view>
      </view>
    </view>

    <!-- 今日 AI 一句话观察 -->
    <view class="card" @tap="goReport">
      <view class="card-hd">
        <text class="card-title">🧠 今日 AI 康养观察</text>
        <text :class="['tag', report?.risk_level === '平稳' ? 'tag-ok' : 'tag-warn']">{{ report?.risk_level || '分析中' }}</text>
      </view>
      <text class="ai-summary">{{ report?.summary || '正在结合近 7 天个人基线分析体征趋势…' }}</text>
      <text class="ai-more">点击查看 7 天基线趋势与完整日报 ›</text>
    </view>
  </view>
</template>

<script setup>
import { computed, onMounted, onUnmounted, ref } from 'vue'
import { api, DEFAULT_WATCH_ID, fmtTime, realtime } from '../../utils/api.js'

const watch = ref(null)
const events = ref([])
const report = ref(null)
const mqttConnected = ref(false)
const wsConnected = ref(realtime.connected)

const latest = computed(() => watch.value?.latest || {})
const activeEvent = computed(() => events.value.find(e => e.status === 'pending' || e.status === 'contacted') || null)
const lastSeenText = computed(() => (watch.value?.last_seen_at ? `更新 ${fmtTime(watch.value.last_seen_at)}` : '已加载基线'))

function ackText(a) {
  return { none: '未联动', sent: '下发中', executed: '已声光报警', cleared: '已消警' }[a] || a
}

async function loadData() {
  try {
    const [ov, rep] = await Promise.all([api.overview(), api.report(DEFAULT_WATCH_ID, 'daily')])
    watch.value = ov.watch
    events.value = ov.recent_events || []
    mqttConnected.value = !!ov.mqtt_connected
    report.value = rep
  } catch (e) {
    uni.showToast({ title: e.message || '连接后端失败', icon: 'none' })
  }
}

async function onSimulateFall() {
  try {
    await api.simulateFall(DEFAULT_WATCH_ID)
    uni.showToast({ title: '已触发疑似跌倒联动', icon: 'none' })
    await loadData()
  } catch (e) {
    uni.showToast({ title: e.message, icon: 'none' })
  }
}

async function handleEvent(status) {
  if (!activeEvent.value) return
  try {
    await api.transitionEvent(activeEvent.value.event_id, {
      status,
      actor: '家属 Uni-app',
      note: status === 'resolved' ? '家属已电话确认安全并远程关闭警灯' : '家属正在联系长者',
      clear_gateway_alarm: status === 'resolved'
    })
    uni.showToast({ title: status === 'resolved' ? '已处置并消警' : '已标记联系中', icon: 'success' })
    await loadData()
  } catch (e) {
    uni.showToast({ title: e.message, icon: 'none' })
  }
}

function goReport() {
  uni.switchTab({ url: '/pages/report/report' })
}

let unsub = null
onMounted(() => {
  loadData()
  unsub = realtime.subscribe(msg => {
    if (msg.type === '_ws_state') {
      wsConnected.value = msg.connected
    } else {
      loadData()
    }
  })
})
onUnmounted(() => {
  if (unsub) unsub()
})
</script>

<style scoped>
.hero-card {
  background: linear-gradient(135deg, rgba(56, 189, 248, 0.16), rgba(167, 139, 250, 0.12));
  border: 1px solid #263554;
  border-radius: 24rpx;
  padding: 28rpx;
  margin-bottom: 24rpx;
}
.hero-top {
  display: flex;
  justify-content: space-between;
  align-items: flex-start;
  margin-bottom: 22rpx;
}
.hero-name {
  display: block;
  font-size: 36rpx;
  font-weight: 700;
  color: #ffffff;
}
.hero-sub {
  display: block;
  font-size: 24rpx;
  color: #94a3b8;
  margin-top: 8rpx;
}
.pill-col {
  display: flex;
  flex-direction: column;
  align-items: flex-end;
}
.hero-actions {
  display: flex;
  gap: 16rpx;
}
.alert-card {
  background: linear-gradient(135deg, rgba(220, 38, 38, 0.25), rgba(153, 27, 27, 0.35));
  border: 1px solid #f87171;
  border-radius: 24rpx;
  padding: 26rpx;
  margin-bottom: 24rpx;
}
.alert-title {
  font-size: 30rpx;
  font-weight: 700;
  color: #fecaca;
}
.alert-desc {
  display: block;
  font-size: 26rpx;
  color: #ffffff;
  line-height: 1.5;
}
.metric-grid {
  display: flex;
  flex-wrap: wrap;
  justify-content: space-between;
  gap: 16rpx;
}
.m-item {
  width: 48%;
  background-color: #192540;
  border: 1px solid #263554;
  border-radius: 18rpx;
  padding: 20rpx;
  box-sizing: border-box;
}
.m-lbl {
  display: block;
  font-size: 22rpx;
  color: #94a3b8;
}
.m-val-row {
  margin-top: 12rpx;
  display: flex;
  align-items: baseline;
}
.m-val {
  font-size: 42rpx;
  font-weight: 700;
  color: #ffffff;
}
.m-unit {
  font-size: 22rpx;
  color: #94a3b8;
  margin-left: 8rpx;
}
.ai-summary {
  display: block;
  font-size: 26rpx;
  color: #cbd5e1;
  line-height: 1.6;
}
.ai-more {
  display: block;
  font-size: 24rpx;
  color: #38bdf8;
  margin-top: 14rpx;
}
</style>
