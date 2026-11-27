<template>
  <view class="page-pad">
    <view class="filter-row">
      <view v-for="t in tabs" :key="t.key" :class="['f-tab', curStatus === t.key ? 'active' : '']" @tap="switchTab(t.key)">
        {{ t.label }}
      </view>
    </view>

    <view v-if="!events.length" class="card" style="text-align:center;color:#94a3b8;padding:60rpx 24rpx;">
      当前筛选下暂无告警工单，系统平稳守护中。
    </view>

    <view v-for="ev in events" :key="ev.event_id" class="card">
      <view class="card-hd">
        <text class="evt-id">{{ ev.event_id }}</text>
        <view>
          <text class="tag tag-blue" style="margin-right:8rpx;">网关:{{ ev.gateway_ack }}</text>
          <text :class="['tag', statusCls(ev.status)]">{{ statusLabel(ev.status) }}</text>
        </view>
      </view>

      <text class="evt-summary">{{ ev.summary }}</text>

      <!-- 全链路审计时间线 -->
      <view class="timeline">
        <view v-for="(step, idx) in ev.timeline || []" :key="idx" class="tl-row">
          <text class="tl-time">{{ fmtTime(step.ts) }}</text>
          <text class="tl-body">[{{ step.actor }}] {{ step.step_name }}{{ step.detail ? ' — ' + step.detail : '' }}</text>
        </view>
      </view>

      <!-- 处置操作区 -->
      <view v-if="ev.status === 'pending' || ev.status === 'contacted'" class="btn-row" style="margin-top:20rpx;">
        <view class="u-btn u-btn-primary" @tap="doTransition(ev.event_id, 'contacted', false)">已联系</view>
        <view class="u-btn u-btn-green" @tap="doTransition(ev.event_id, 'resolved', true)">已处理并消警</view>
        <view class="u-btn" @tap="doTransition(ev.event_id, 'false_alarm', true)">误报取消</view>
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

function statusLabel(s) {
  return { pending: '待确认', contacted: '已联系', resolved: '已处理', archived: '已归档', false_alarm: '误报取消' }[s] || s
}
function statusCls(s) {
  return { pending: 'tag-err', contacted: 'tag-warn', resolved: 'tag-ok', archived: 'tag-blue', false_alarm: 'tag-blue' }[s] || 'tag-blue'
}

async function loadEvents() {
  try {
    const res = await api.events(curStatus.value, 50)
    events.value = res.events || []
  } catch (e) {
    uni.showToast({ title: e.message, icon: 'none' })
  }
}

function switchTab(k) {
  curStatus.value = k
  loadEvents()
}

async function doTransition(eventId, status, clearAlarm) {
  const noteMap = {
    contacted: '家属已拨打电话跟进',
    resolved: '确认长者安全，远程关闭家庭终端警灯',
    false_alarm: '确认动作误触，取消预警并消警'
  }
  try {
    await api.transitionEvent(eventId, {
      status,
      actor: '家属 Uni-app',
      note: noteMap[status] || '',
      clear_gateway_alarm: clearAlarm
    })
    uni.showToast({ title: '工单已更新', icon: 'success' })
    loadEvents()
  } catch (e) {
    uni.showToast({ title: e.message, icon: 'none' })
  }
}

let unsub = null
onMounted(() => {
  loadEvents()
  unsub = realtime.subscribe(msg => {
    if (msg.type !== '_ws_state') loadEvents()
  })
})
onUnmounted(() => {
  if (unsub) unsub()
})
</script>

<style scoped>
.filter-row {
  display: flex;
  gap: 12rpx;
  margin-bottom: 24rpx;
}
.f-tab {
  flex: 1;
  text-align: center;
  padding: 14rpx 0;
  border-radius: 14rpx;
  font-size: 26rpx;
  color: #94a3b8;
  background-color: #131c31;
  border: 1px solid #263554;
}
.f-tab.active {
  color: #ffffff;
  background-color: #0284c7;
  border-color: #0284c7;
  font-weight: 600;
}
.evt-id {
  font-size: 26rpx;
  font-weight: 700;
  color: #ffffff;
}
.evt-summary {
  display: block;
  font-size: 26rpx;
  color: #f1f5f9;
  line-height: 1.5;
  margin-bottom: 16rpx;
}
.timeline {
  border-left: 4rpx solid #334155;
  padding-left: 18rpx;
}
.tl-row {
  margin-bottom: 10rpx;
}
.tl-time {
  font-size: 22rpx;
  color: #38bdf8;
  margin-right: 10rpx;
}
.tl-body {
  font-size: 22rpx;
  color: #94a3b8;
}
</style>
