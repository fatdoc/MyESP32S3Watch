<template>
  <view class="page-pad">
    <!-- 个人 7 天心率基线趋势 -->
    <view class="card">
      <view class="card-hd">
        <text class="card-title">心率趋势与个人基线</text>
        <text class="card-sub">均值 {{ hrBase.mean }} ± {{ hrBase.std }} BPM</text>
      </view>
      <view class="base-tip">
        参考稳态基线区间：{{ hrBase.low }} ~ {{ hrBase.high }} BPM（样本 {{ sampleCount }} 条）
      </view>
      <view class="bar-chart">
        <view v-for="(item, idx) in recentBars" :key="idx" class="bar-col">
          <text class="bar-num">{{ item.hr }}</text>
          <view class="bar-track">
            <view class="bar-fill" :style="{ height: item.pct + '%', backgroundColor: item.over ? '#f87171' : '#38bdf8' }"></view>
          </view>
        </view>
      </view>
    </view>

    <!-- AI 康养观察日报 / 周报 -->
    <view class="card">
      <view class="card-hd">
        <text class="card-title">🧠 AI 康养观察报告</text>
        <view class="seg-row">
          <text :class="['seg', period === 'daily' ? 'on' : '']" @tap="loadReport('daily')">日报</text>
          <text :class="['seg', period === 'weekly' ? 'on' : '']" @tap="loadReport('weekly')">周报</text>
        </view>
      </view>

      <view v-if="report" class="rep-box">
        <view class="rep-top">
          <text class="rep-title">{{ report.title }}</text>
          <text :class="['tag', report.risk_level === '平稳' ? 'tag-ok' : 'tag-warn']">{{ report.risk_level }}</text>
        </view>
        <text class="rep-summary">{{ report.summary }}</text>

        <view class="rep-sec">
          <text class="rep-sec-hd">核心统计指标</text>
          <text v-for="(h, i) in report.highlights || []" :key="i" class="rep-li">• {{ h }}</text>
        </view>

        <view class="rep-sec">
          <text class="rep-sec-hd">照护建议</text>
          <text v-for="(s, i) in report.suggestions || []" :key="i" class="rep-li">• {{ s }}</text>
        </view>

        <text class="disclaimer">{{ report.disclaimer }}</text>
      </view>
    </view>
  </view>
</template>

<script setup>
import { computed, onMounted, ref } from 'vue'
import { api, DEFAULT_WATCH_ID } from '../../utils/api.js'

const period = ref('daily')
const report = ref(null)
const records = ref([])
const baseline = ref(null)

const hrBase = computed(() => baseline.value?.baseline?.heart_rate || { mean: '--', std: '--', low: 55, high: 95 })
const sampleCount = computed(() => baseline.value?.sample_count || 0)
const recentBars = computed(() => {
  const list = records.value.filter(r => r.heart_rate > 0).slice(-12)
  const hi = Number(hrBase.value.high || 100)
  return list.map(r => ({
    hr: r.heart_rate,
    pct: Math.max(15, Math.min(100, Math.round(((r.heart_rate - 40) / 100) * 100))),
    over: r.heart_rate > hi
  }))
})

async function loadAll() {
  try {
    const [tel, base] = await Promise.all([api.telemetry(DEFAULT_WATCH_ID, 30), api.baseline(DEFAULT_WATCH_ID)])
    records.value = tel.records || []
    baseline.value = base
    await loadReport(period.value)
  } catch (e) {
    uni.showToast({ title: e.message, icon: 'none' })
  }
}

async function loadReport(p) {
  period.value = p
  try {
    report.value = await api.report(DEFAULT_WATCH_ID, p)
  } catch (e) {
    uni.showToast({ title: e.message, icon: 'none' })
  }
}

onMounted(loadAll)
</script>

<style scoped>
.base-tip {
  font-size: 22rpx;
  color: #34d399;
  margin-bottom: 20rpx;
}
.bar-chart {
  display: flex;
  align-items: flex-end;
  justify-content: space-between;
  height: 240rpx;
  background-color: #0d1526;
  border: 1px solid #263554;
  border-radius: 16rpx;
  padding: 20rpx 16rpx 14rpx;
}
.bar-col {
  flex: 1;
  display: flex;
  flex-direction: column;
  align-items: center;
  height: 100%;
}
.bar-num {
  font-size: 18rpx;
  color: #94a3b8;
  margin-bottom: 6rpx;
}
.bar-track {
  flex: 1;
  width: 22rpx;
  background-color: #192540;
  border-radius: 8rpx;
  display: flex;
  align-items: flex-end;
  overflow: hidden;
}
.bar-fill {
  width: 100%;
  border-radius: 8rpx;
}
.seg-row {
  display: flex;
  gap: 10rpx;
}
.seg {
  font-size: 22rpx;
  padding: 6rpx 18rpx;
  border-radius: 10rpx;
  background-color: #192540;
  color: #94a3b8;
}
.seg.on {
  background-color: #0284c7;
  color: #ffffff;
}
.rep-top {
  display: flex;
  justify-content: space-between;
  align-items: center;
  margin-bottom: 14rpx;
}
.rep-title {
  font-size: 28rpx;
  font-weight: 700;
  color: #ffffff;
}
.rep-summary {
  display: block;
  font-size: 26rpx;
  color: #e2e8f0;
  line-height: 1.6;
  margin-bottom: 18rpx;
}
.rep-sec {
  margin-bottom: 16rpx;
}
.rep-sec-hd {
  display: block;
  font-size: 24rpx;
  font-weight: 700;
  color: #38bdf8;
  margin-bottom: 8rpx;
}
.rep-li {
  display: block;
  font-size: 24rpx;
  color: #cbd5e1;
  line-height: 1.6;
}
.disclaimer {
  display: block;
  font-size: 20rpx;
  color: #64748b;
  margin-top: 16rpx;
  padding-top: 14rpx;
  border-top: 1px solid #263554;
}
</style>
