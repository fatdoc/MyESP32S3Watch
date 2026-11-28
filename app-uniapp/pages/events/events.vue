<template>
  <view class="page-pad">
    <view class="seg-bar">
      <view v-for="t in tabs" :key="t.key" :class="['seg-item', curStatus === t.key ? 'active' : '']" @tap="switchTab(t.key)">
        {{ t.label }}
      </view>
    </view>

    <view v-if="!events.length" class="card" style="text-align:center;padding:50rpx 24rpx;">
      <image src="/static/img/empty_safe.jpg" mode="aspectFit" style="width:320rpx;height:320rpx;border-radius:28rpx;margin-bottom:16rpx;" />
      <text style="display:block;font-size:28rpx;font-weight:700;color:#0f172a;">一切平安，暂无待处理告警</text>
      <text style="display:block;font-size:22rpx;color:#94a3b8;margin-top:8rpx;">腕表与居家应急终端持续为您守护长者</text>
    </view>

    <view v-for="ev in events" :key="ev.event_id" class="card">
      <view class="card-hd" style="margin-bottom:12rpx;">
        <text class="evt-id">{{ ev.event_id }}</text>
        <view>
          <text class="tag tag-blue" style="margin-right:8rpx;">网关:{{ ev.gateway_ack }}</text>
          <text :class="['tag', statusCls(ev.status)]">{{ statusLabel(ev.status) }}</text>
        </view>
      </view>
      <text class="evt-summary">{{ ev.summary }}</text>
      <view class="timeline">
        <view v-for="(step, idx) in ev.timeline || []" :key="idx" class="tl-row">
          <text class="tl-time">{{ fmtTime(step.ts) }}</text>
          <text class="tl-body">{{ step.step_name }} · {{ step.actor }}{{ step.detail ? ' — ' + step.detail : '' }}</text>
        </view>
      </view>
      <view v-if="ev.status === 'pending' || ev.status === 'contacted'" class="btn-row" style="margin-top:20rpx;">
        <view class="u-btn u-btn-blue" @tap="doTransition(ev.event_id, 'contacted', false)">已联系</view>
        <view class="u-btn u-btn-primary" @tap="doTransition(ev.event_id, 'resolved', true)">处理并消警</view>
        <view class="u-btn" @tap="doTransition(ev.event_id, 'false_alarm', true)">误报</view>
      </view>
    </view>
  </view>
</template>

<script setup>
import { onMounted, onUnmounted, ref } from 'vue'
import { api, fmtTime, realtime } from '../../utils/api.js'

const tabs = [
  { key: '', label: '全部' },
  { key: 'pending', label: '待确认' },
  { key: 'contacted', label: '已联系' },
  { key: 'resolved', label: '已处理' }
]
const curStatus = ref('')
const events = ref([])

function statusLabel(s) { return { pending: '待确认', contacted: '已联系', resolved: '已处理', archived: '已归档', false_alarm: '误报取消' }[s] || s }
function statusCls(s) { return { pending: 'tag-err', contacted: 'tag-warn', resolved: 'tag-ok', archived: 'tag-blue', false_alarm: 'tag-blue' }[s] || 'tag-blue' }

async function loadEvents() {
  try {
    const res = await api.events(curStatus.value, 50)
    events.value = res.events || []
  } catch (e) { uni.showToast({ title: e.message, icon: 'none' }) }
}
function switchTab(k) { curStatus.value = k; loadEvents() }

async function doTransition(eventId, status, clearAlarm) {
  const noteMap = { contacted: '家属已拨打电话跟进', resolved: '确认长者安全，远程关闭家庭警灯', false_alarm: '确认误触，取消预警并消警' }
  try {
    await api.transitionEvent(eventId, { status, actor: '家属 Uni-app', note: noteMap[status] || '', clear_gateway_alarm: clearAlarm })
    uni.showToast({ title: '工单已更新', icon: 'success' })
    loadEvents()
  } catch (e) { uni.showToast({ title: e.message, icon: 'none' }) }
}

let unsub = null
onMounted(() => { loadEvents(); unsub = realtime.subscribe(msg => { if (msg.type !== '_ws_state') loadEvents() }) })
onUnmounted(() => { if (unsub) unsub() })
</script>

<style scoped>
.seg-bar { display: flex; background: #e2e8f0; padding: 8rpx; border-radius: 22rpx; margin-bottom: 24rpx; gap: 8rpx; }
.seg-item { flex: 1; text-align: center; padding: 12rpx 0; border-radius: 16rpx; font-size: 24rpx; font-weight: 600; color: #475569; }
.seg-item.active { background: #ffffff; color: #0f172a; box-shadow: 0 4rpx 14rpx rgba(15,23,42,0.08); }
.evt-id { font-size: 26rpx; font-weight: 700; color: #0f172a; }
.evt-summary { display: block; font-size: 25rpx; color: #334155; line-height: 1.5; margin-bottom: 16rpx; }
.timeline { border-left: 4rpx solid #ccfbf1; padding-left: 20rpx; }
.tl-row { margin-bottom: 10rpx; }
.tl-time { font-size: 22rpx; font-weight: 700; color: #0d9488; margin-right: 10rpx; }
.tl-body { font-size: 22rpx; color: #475569; }
</style>
