<template>
  <view class="page-pad">
    <!-- 顶部翡翠渐变长者守护卡 -->
    <view class="hero-card">
      <view class="hero-top">
        <view class="elder-row">
          <image class="avatar" src="/static/img/elder_avatar.jpg" mode="aspectFill" />
          <view>
            <text class="hero-name">{{ watch?.elder_name || '张爷爷 · 74岁' }}</text>
            <text class="hero-sub">腕表 {{ watch?.online ? '在线守护' : '待机中' }} · 电量 {{ watch?.battery ?? 88 }}%</text>
          </view>
        </view>
        <view class="score-pill">
          <text class="score-num">{{ activeEvent ? '76' : '94' }}</text>
          <text class="score-lbl">守护分</text>
        </view>
      </view>
      <view class="hero-foot">
        <view class="status-group">
          <text class="mini-pill">{{ wsConnected ? '● 实时已连' : '○ 重连中' }}</text>
          <text class="mini-pill">{{ mqttConnected ? '● EMQX 已连' : '○ EMQX 待连' }}</text>
        </view>
        <view class="sim-btn" @tap="onSimulateFall">🚨 演练跌倒</view>
      </view>
    </view>

    <!-- 紧急跌倒告警卡 -->
    <view v-if="activeEvent" class="alert-card">
      <view class="card-hd" style="margin-bottom:12rpx;">
        <view style="display:flex;align-items:center;gap:14rpx;">
          <image src="/static/img/fall_alert.jpg" mode="aspectFill" style="width:68rpx;height:68rpx;border-radius:18rpx;" />
          <text class="alert-title">检测到疑似跌倒预警</text>
        </view>
        <text class="tag tag-ok">{{ ackText(activeEvent.gateway_ack) }}</text>
      </view>
      <text class="alert-desc">{{ activeEvent.summary }}</text>
      <view class="btn-row" style="margin-top:18rpx;">
        <view class="u-btn u-btn-blue" @tap="handleEvent('contacted')">📞 已联系长者</view>
        <view class="u-btn u-btn-primary" @tap="handleEvent('resolved')">✅ 处置并消警</view>
      </view>
    </view>

    <!-- 2x2 商业康养体征卡 -->
    <view class="metric-grid">
      <view class="m-card">
        <view class="m-top">
          <text class="m-name">实时心率</text>
          <view class="m-ico ico-rose">❤️</view>
        </view>
        <view class="m-val-row"><text class="m-val">{{ latest.heart_rate ?? 74 }}</text><text class="m-unit">BPM</text></view>
        <view class="m-bar"><view class="m-fill" style="width:72%;background:#f43f5e;"></view></view>
      </view>

      <view class="m-card">
        <view class="m-top">
          <text class="m-name">血氧饱和度</text>
          <view class="m-ico ico-sky">💧</view>
        </view>
        <view class="m-val-row"><text class="m-val">{{ latest.spo2 ?? 98 }}</text><text class="m-unit">%</text></view>
        <view class="m-bar"><view class="m-fill" :style="{ width: (latest.spo2 ?? 98) + '%', background: '#0ea5e9' }"></view></view>
      </view>

      <view class="m-card">
        <view class="m-top">
          <text class="m-name">今日步数</text>
          <view class="m-ico ico-amber">👟</view>
        </view>
        <view class="m-val-row"><text class="m-val">{{ latest.step_count ?? 3460 }}</text><text class="m-unit">步</text></view>
        <view class="m-bar"><view class="m-fill" style="width:58%;background:#f59e0b;"></view></view>
      </view>

      <view class="m-card">
        <view class="m-top">
          <text class="m-name">体表温度</text>
          <view class="m-ico ico-teal">🌡️</view>
        </view>
        <view class="m-val-row"><text class="m-val">{{ latest.body_temp != null ? Number(latest.body_temp).toFixed(1) : '36.5' }}</text><text class="m-unit">℃</text></view>
        <view class="m-bar"><view class="m-fill" style="width:65%;background:#0d9488;"></view></view>
      </view>
    </view>

    <!-- 睡眠与湿度条 -->
    <view class="card split-card">
      <view>
        <text class="card-sub">昨晚睡眠 / 深睡</text>
        <text class="split-val" style="color:#6366f1;">{{ latest.sleep_minutes ?? 430 }} / {{ latest.deep_sleep_minutes ?? 115 }} min</text>
      </view>
      <view class="split-div"></view>
      <view style="text-align:right;">
        <text class="card-sub">体表湿度 · AHT20</text>
        <text class="split-val" style="color:#0d9488;">{{ latest.body_humidity != null ? Number(latest.body_humidity).toFixed(0) : 52 }} %RH</text>
      </view>
    </view>

    <!-- AI 今日观察气泡 -->
    <view class="ai-bubble" @tap="goReport">
      <view class="card-hd" style="margin-bottom:10rpx;">
        <view style="display:flex;align-items:center;gap:14rpx;">
          <image src="/static/img/ai_assistant.jpg" mode="aspectFill" style="width:56rpx;height:56rpx;border-radius:16rpx;background:#fff;" />
          <text class="ai-hd-txt">颐护 AI 今日观察</text>
        </view>
        <text :class="['tag', report?.risk_level === '平稳' ? 'tag-ok' : 'tag-warn']">{{ report?.risk_level || '平稳' }}</text>
      </view>
      <text class="ai-summary">{{ report?.summary || '正在结合近 7 天个人基线分析体征趋势…' }}</text>
      <text class="ai-more">查看 7 天基线趋势与完整日报 ›</text>
    </view>
  </view>
</template>

<script setup>
import { computed, onMounted, onUnmounted, ref } from 'vue'
import { api, DEFAULT_WATCH_ID, realtime } from '../../utils/api.js'

const watch = ref(null)
const events = ref([])
const report = ref(null)
const mqttConnected = ref(false)
const wsConnected = ref(realtime.connected)

const latest = computed(() => watch.value?.latest || {})
const activeEvent = computed(() => events.value.find(e => e.status === 'pending' || e.status === 'contacted') || null)

function ackText(a) {
  return { none: '未联动', sent: '下发中', executed: '家庭警灯已响', cleared: '已消警' }[a] || a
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
    if (msg.type === '_ws_state') wsConnected.value = msg.connected
    else loadData()
  })
})
onUnmounted(() => { if (unsub) unsub() })
</script>

<style scoped>
.hero-card {
  background: linear-gradient(135deg, #0d9488 0%, #0284c7 100%);
  border-radius: 36rpx;
  padding: 32rpx;
  color: #ffffff;
  margin-bottom: 24rpx;
  box-shadow: 0 18rpx 40rpx rgba(13, 148, 136, 0.25);
}
.hero-top { display: flex; justify-content: space-between; align-items: center; }
.elder-row { display: flex; align-items: center; gap: 20rpx; }
.avatar {
  width: 88rpx; height: 88rpx; border-radius: 26rpx;
  background: rgba(255,255,255,0.22); border: 2rpx solid rgba(255,255,255,0.35);
  display: flex; align-items: center; justify-content: center; font-size: 44rpx;
}
.hero-name { display: block; font-size: 34rpx; font-weight: 700; }
.hero-sub { display: block; font-size: 22rpx; opacity: 0.9; margin-top: 6rpx; }
.score-pill {
  width: 96rpx; height: 96rpx; border-radius: 50%;
  border: 6rpx solid rgba(255,255,255,0.85);
  display: flex; flex-direction: column; align-items: center; justify-content: center;
}
.score-num { font-size: 32rpx; font-weight: 800; line-height: 1; }
.score-lbl { font-size: 18rpx; opacity: 0.9; margin-top: 4rpx; }
.hero-foot {
  margin-top: 24rpx; padding-top: 20rpx;
  border-top: 1px solid rgba(255,255,255,0.2);
  display: flex; justify-content: space-between; align-items: center;
}
.status-group { display: flex; gap: 14rpx; }
.mini-pill { font-size: 20rpx; opacity: 0.92; }
.sim-btn {
  background: rgba(255,255,255,0.22); border: 1px solid rgba(255,255,255,0.4);
  padding: 10rpx 22rpx; border-radius: 999rpx; font-size: 22rpx; font-weight: 700;
}
.alert-card {
  background: linear-gradient(135deg, #fff1f2 0%, #ffe4e6 100%);
  border: 2rpx solid #fda4af; border-radius: 32rpx; padding: 26rpx; margin-bottom: 24rpx;
}
.alert-title { font-size: 28rpx; font-weight: 800; color: #be123c; }
.alert-desc { display: block; font-size: 25rpx; color: #881337; line-height: 1.5; }
.metric-grid { display: flex; flex-wrap: wrap; justify-content: space-between; gap: 18rpx; margin-bottom: 24rpx; }
.m-card {
  width: 48%; background: #ffffff; border-radius: 30rpx; padding: 24rpx; box-sizing: border-box;
  box-shadow: 0 10rpx 32rpx rgba(15, 23, 42, 0.05);
}
.m-top { display: flex; justify-content: space-between; align-items: center; }
.m-name { font-size: 24rpx; font-weight: 600; color: #475569; }
.m-ico { width: 56rpx; height: 56rpx; border-radius: 18rpx; display: flex; align-items: center; justify-content: center; font-size: 28rpx; }
.ico-rose { background: #ffe4e6; }
.ico-sky { background: #e0f2fe; }
.ico-amber { background: #fef3c7; }
.ico-teal { background: #ccfbf1; }
.m-val-row { margin-top: 18rpx; display: flex; align-items: baseline; }
.m-val { font-size: 48rpx; font-weight: 800; color: #0f172a; }
.m-unit { font-size: 22rpx; color: #94a3b8; margin-left: 6rpx; }
.m-bar { height: 10rpx; background: #f1f5f9; border-radius: 999rpx; overflow: hidden; margin-top: 14rpx; }
.m-fill { height: 100%; border-radius: 999rpx; }
.split-card { display: flex; justify-content: space-between; align-items: center; }
.split-val { display: block; font-size: 30rpx; font-weight: 800; margin-top: 6rpx; }
.split-div { width: 2rpx; height: 54rpx; background: #e2e8f0; }
.ai-bubble {
  background: linear-gradient(135deg, #f0fdfa 0%, #eff6ff 100%);
  border: 2rpx solid #ccfbf1; border-radius: 32rpx; padding: 26rpx;
}
.ai-hd-txt { font-size: 28rpx; font-weight: 800; color: #0f766e; }
.ai-summary { display: block; font-size: 25rpx; color: #334155; line-height: 1.6; }
.ai-more { display: block; font-size: 23rpx; font-weight: 700; color: #0284c7; margin-top: 14rpx; }
</style>
