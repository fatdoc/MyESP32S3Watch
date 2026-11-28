<template>
  <view class="page-pad">
    <view class="card">
      <view class="card-hd">
        <text class="card-title">心率趋势与个人基线</text>
        <text class="tag tag-ok">7天基线</text>
      </view>
      <text class="base-tip">稳态基线：{{ hrBase.low }} ~ {{ hrBase.high }} BPM（均值 {{ hrBase.mean }}）</text>
      <view class="bar-chart">
        <view v-for="(item, idx) in recentBars" :key="idx" class="bar-col">
          <text class="bar-num">{{ item.hr }}</text>
          <view class="bar-track">
            <view class="bar-fill" :style="{ height: item.pct + '%', backgroundColor: item.over ? '#e11d48' : '#0d9488' }"></view>
          </view>
        </view>
      </view>
    </view>

    <!-- AI 专属康养报告生成器 -->
    <view class="card">
      <view class="card-hd">
        <view style="display:flex;align-items:center;gap:12rpx;">
          <image src="/static/img/ai_assistant.jpg" mode="aspectFill" style="width:52rpx;height:52rpx;border-radius:14rpx;" />
          <text class="card-title">✨ AI 专属康养报告生成器</text>
        </view>
      </view>
      <view class="focus-row">
        <text v-for="f in focusOpts" :key="f.key" :class="['f-chip', curFocus === f.key ? 'on' : '']" @tap="curFocus = f.key">{{ f.label }}</text>
      </view>
      <input v-model="aiQuestion" class="ai-input" placeholder="输入关心的问题，如：明天适合出门散步吗？" placeholder-style="color:#94a3b8" />
      <view class="btn-row" style="margin-top:16rpx;">
        <view class="u-btn u-btn-primary" @tap="onGenerateAi">{{ generating ? '✨ AI 思考生成中…' : '✨ 一键生成 AI 报告' }}</view>
        <view class="u-btn" style="flex:0.45;" @tap="onCopyAi">复制</view>
      </view>

      <!-- AI 思考等待阶段 -->
      <view v-if="thinkingStage" class="think-box">
        <view class="think-hd">
          <view class="think-dot"></view>
          <text class="think-title">颐护 AI 多模态引擎推理中…</text>
        </view>
        <view v-for="(st, idx) in thinkSteps" :key="idx" class="think-step">
          <text :class="['ts-ico', idx < thinkStepIdx ? 'done' : (idx === thinkStepIdx ? 'cur' : '')]">
            {{ idx < thinkStepIdx ? '✓' : (idx === thinkStepIdx ? '●' : '○') }}
          </text>
          <text :class="['ts-txt', idx <= thinkStepIdx ? 'active' : '']">{{ st }}</text>
        </view>
      </view>

      <!-- 打字机流式输出区 -->
      <view v-if="genReport && typedSections.length" class="gen-box">
        <view class="rep-top">
          <text class="rep-title">{{ genReport.title }}</text>
          <text :class="['tag', genReport.risk_level === '平稳' ? 'tag-ok' : 'tag-warn']">{{ genReport.risk_level }}</text>
        </view>
        <view v-for="(sec, idx) in typedSections" :key="idx" class="gen-sec">
          <text class="rep-sec-hd">{{ sec.heading }}</text>
          <text class="rep-li">{{ sec.shown }}<text v-if="typing && idx === typedSections.length - 1" class="cursor">▍</text></text>
        </view>
        <text v-if="!typing" class="disclaimer">{{ genReport.disclaimer }}</text>
      </view>
    </view>

    <view class="card">
      <view class="card-hd">
        <view style="display:flex;align-items:center;gap:12rpx;">
          <image src="/static/img/ai_assistant.jpg" mode="aspectFill" style="width:52rpx;height:52rpx;border-radius:14rpx;" />
          <text class="card-title">常规观察摘要</text>
        </view>
        <view class="seg-mini">
          <text :class="['sm-btn', period === 'daily' ? 'on' : '']" @tap="loadReport('daily')">日报</text>
          <text :class="['sm-btn', period === 'weekly' ? 'on' : '']" @tap="loadReport('weekly')">周报</text>
        </view>
      </view>

      <view v-if="report">
        <view class="rep-top">
          <text class="rep-title">{{ report.title }}</text>
          <text :class="['tag', report.risk_level === '平稳' ? 'tag-ok' : 'tag-warn']">{{ report.risk_level }}</text>
        </view>
        <text class="rep-summary">{{ report.summary }}</text>
        <view class="rep-panel">
          <text class="rep-sec-hd">核心基线统计</text>
          <text v-for="(h, i) in report.highlights || []" :key="i" class="rep-li">• {{ h }}</text>
        </view>
        <view class="rep-panel" style="background:#f0fdfa;">
          <text class="rep-sec-hd" style="color:#0f766e;">照护行动建议</text>
          <text v-for="(s, i) in report.suggestions || []" :key="i" class="rep-li">• {{ s }}</text>
        </view>
        <text class="disclaimer">{{ report.disclaimer }}</text>
      </view>
    </view>
  </view>
</template>

<script setup>
import { computed, onMounted, onUnmounted, ref } from 'vue'
import { api, DEFAULT_WATCH_ID } from '../../utils/api.js'

const period = ref('daily')
const report = ref(null)
const records = ref([])
const baseline = ref(null)
const focusOpts = [
  { key: 'daily', label: '今日速览' },
  { key: 'weekly', label: '7天周报' },
  { key: 'sleep', label: '睡眠心率' },
  { key: 'fall_review', label: '跌倒复盘' }
]
const thinkSteps = [
  '读取腕表近 7 天心率 / 血氧 / 步数时序数据',
  '计算个人稳态基线区间与异常波动标准差',
  '融合跌倒告警工单，生成可解释康养建议'
]
const curFocus = ref('daily')
const aiQuestion = ref('')
const generating = ref(false)
const thinkingStage = ref(false)
const thinkStepIdx = ref(0)
const typing = ref(false)
const genReport = ref(null)
const typedSections = ref([])

let typeTimer = null
let runToken = 0

function stopTimers() {
  if (typeTimer) {
    clearInterval(typeTimer)
    typeTimer = null
  }
}

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms))

async function onGenerateAi() {
  if (generating.value) return
  stopTimers()
  const myToken = ++runToken
  generating.value = true
  thinkingStage.value = true
  typing.value = false
  thinkStepIdx.value = 0
  genReport.value = null
  typedSections.value = []

  try {
    // 后台并发请求真实数据，前台展示 3 阶段 AI 深度思考进度
    const reqPromise = api.generateAiReport(curFocus.value, aiQuestion.value.trim(), DEFAULT_WATCH_ID)
    await sleep(550)
    if (myToken !== runToken) return
    thinkStepIdx.value = 1
    await sleep(600)
    if (myToken !== runToken) return
    thinkStepIdx.value = 2
    const data = await reqPromise
    await sleep(500)
    if (myToken !== runToken) return

    thinkingStage.value = false
    genReport.value = data
    startTypewriter(data.sections || [], myToken)
  } catch (e) {
    thinkingStage.value = false
    generating.value = false
    uni.showToast({ title: e.message || '生成失败', icon: 'none' })
  }
}

function startTypewriter(sections, myToken) {
  if (!sections.length) {
    generating.value = false
    return
  }
  typing.value = true
  let secIdx = 0
  let charIdx = 0
  typedSections.value = [{ heading: sections[0].heading, shown: '' }]

  typeTimer = setInterval(() => {
    if (myToken !== runToken) {
      stopTimers()
      return
    }
    const full = sections[secIdx].content || ''
    if (charIdx < full.length) {
      // 每次吐出 2 个字，流畅自然不拖沓
      charIdx = Math.min(full.length, charIdx + 2)
      typedSections.value[secIdx].shown = full.slice(0, charIdx)
    } else {
      secIdx++
      if (secIdx >= sections.length) {
        stopTimers()
        typing.value = false
        generating.value = false
        uni.showToast({ title: 'AI 报告生成完毕', icon: 'success' })
      } else {
        charIdx = 0
        typedSections.value.push({ heading: sections[secIdx].heading, shown: '' })
      }
    }
  }, 30)
}

function onCopyAi() {
  if (!genReport.value?.plain_text || typing.value) return uni.showToast({ title: '请等待报告生成完成', icon: 'none' })
  uni.setClipboardData({ data: genReport.value.plain_text })
}

onUnmounted(stopTimers)

const hrBase = computed(() => baseline.value?.baseline?.heart_rate || { mean: '--', std: '--', low: 58, high: 92 })
const recentBars = computed(() => {
  const list = records.value.filter(r => r.heart_rate > 0).slice(-12)
  const hi = Number(hrBase.value.high || 100)
  return list.map(r => ({
    hr: r.heart_rate,
    pct: Math.max(18, Math.min(100, Math.round(((r.heart_rate - 40) / 90) * 100))),
    over: r.heart_rate > hi
  }))
})

async function loadAll() {
  try {
    const [tel, base] = await Promise.all([api.telemetry(DEFAULT_WATCH_ID, 30), api.baseline(DEFAULT_WATCH_ID)])
    records.value = tel.records || []
    baseline.value = base
    await loadReport(period.value)
  } catch (e) { uni.showToast({ title: e.message, icon: 'none' }) }
}
async function loadReport(p) {
  period.value = p
  try { report.value = await api.report(DEFAULT_WATCH_ID, p) } catch (e) {}
}
onMounted(loadAll)
</script>

<style scoped>
.base-tip { display: block; font-size: 22rpx; color: #0d9488; font-weight: 600; margin-bottom: 20rpx; }
.bar-chart { display: flex; align-items: flex-end; justify-content: space-between; height: 240rpx; background: #f8fafc; border-radius: 22rpx; padding: 20rpx 16rpx 14rpx; }
.bar-col { flex: 1; display: flex; flex-direction: column; align-items: center; height: 100%; }
.bar-num { font-size: 18rpx; color: #64748b; margin-bottom: 6rpx; }
.bar-track { flex: 1; width: 20rpx; background: #e2e8f0; border-radius: 999rpx; display: flex; align-items: flex-end; overflow: hidden; }
.bar-fill { width: 100%; border-radius: 999rpx; }
.seg-mini { display: flex; gap: 8rpx; }
.sm-btn { font-size: 22rpx; padding: 6rpx 18rpx; border-radius: 999rpx; background: #f1f5f9; color: #475569; font-weight: 600; }
.sm-btn.on { background: #0d9488; color: #ffffff; }
.rep-top { display: flex; justify-content: space-between; align-items: center; margin-bottom: 14rpx; }
.rep-title { font-size: 28rpx; font-weight: 700; color: #0f172a; }
.rep-summary { display: block; font-size: 25rpx; color: #334155; line-height: 1.6; margin-bottom: 18rpx; }
.rep-panel { background: #f8fafc; border-radius: 22rpx; padding: 20rpx; margin-bottom: 16rpx; }
.rep-sec-hd { display: block; font-size: 23rpx; font-weight: 700; color: #0284c7; margin-bottom: 8rpx; }
.rep-li { display: block; font-size: 24rpx; color: #475569; line-height: 1.6; }
.disclaimer { display: block; font-size: 20rpx; color: #94a3b8; margin-top: 12rpx; }
.focus-row { display: flex; flex-wrap: wrap; gap: 12rpx; margin-bottom: 16rpx; }
.f-chip { font-size: 22rpx; padding: 8rpx 20rpx; border-radius: 999rpx; background: #f1f5f9; color: #475569; font-weight: 600; }
.f-chip.on { background: #0d9488; color: #ffffff; }
.ai-input { background: #f8fafc; border: 2rpx solid #e2e8f0; border-radius: 20rpx; height: 78rpx; padding: 0 22rpx; font-size: 25rpx; color: #0f172a; box-sizing: border-box; }
.gen-box { margin-top: 22rpx; background: linear-gradient(135deg, #f0fdfa 0%, #eff6ff 100%); border: 2rpx solid #ccfbf1; border-radius: 24rpx; padding: 22rpx; }
.gen-sec { background: #ffffff; border-radius: 18rpx; padding: 16rpx 18rpx; margin-bottom: 14rpx; }
.think-box { margin-top: 22rpx; background: #f8fafc; border: 2rpx solid #e2e8f0; border-radius: 22rpx; padding: 22rpx; }
.think-hd { display: flex; align-items: center; gap: 12rpx; margin-bottom: 14rpx; }
.think-dot { width: 16rpx; height: 16rpx; border-radius: 50%; background: #0d9488; animation: blink 1s infinite; }
.think-title { font-size: 25rpx; font-weight: 700; color: #0f766e; }
.think-step { display: flex; align-items: center; gap: 10rpx; margin-bottom: 8rpx; }
.ts-ico { font-size: 22rpx; color: #cbd5e1; width: 28rpx; text-align: center; }
.ts-ico.done { color: #10b981; font-weight: 800; }
.ts-ico.cur { color: #0d9488; animation: blink 0.8s infinite; }
.ts-txt { font-size: 23rpx; color: #94a3b8; }
.ts-txt.active { color: #334155; font-weight: 600; }
.cursor { color: #0d9488; font-weight: 800; animation: blink 0.7s infinite; }
@keyframes blink { 0%, 100% { opacity: 1; } 50% { opacity: 0.15; } }
</style>
