// 统一 API 与 WebSocket 封装（兼容 Uni-app H5 / Android App / 小程序）

const STORAGE_KEY_BASE = 'yihu_api_base'
const DEFAULT_BASE = 'http://127.0.0.1:8099'
export const DEFAULT_WATCH_ID = 'ESP32S3Watch'
export const DEFAULT_GATEWAY_ID = 'GW-HOME-01'

export function getApiBase() {
  try {
    const saved = uni.getStorageSync(STORAGE_KEY_BASE)
    if (saved && typeof saved === 'string' && saved.trim()) {
      return saved.trim().replace(/\/+$/, '')
    }
  } catch (e) {}
  return DEFAULT_BASE
}

export function setApiBase(url) {
  const clean = (url || DEFAULT_BASE).trim().replace(/\/+$/, '')
  uni.setStorageSync(STORAGE_KEY_BASE, clean)
  realtime.reconnect()
  return clean
}

export function request(path, method = 'GET', data = undefined) {
  return new Promise((resolve, reject) => {
    uni.request({
      url: `${getApiBase()}${path}`,
      method,
      data,
      header: { 'Content-Type': 'application/json' },
      timeout: 8000,
      success(res) {
        if (res.statusCode >= 200 && res.statusCode < 300) {
          resolve(res.data)
        } else {
          reject(new Error(res.data?.detail || `HTTP ${res.statusCode}`))
        }
      },
      fail(err) {
        reject(new Error(err?.errMsg || '网络请求失败，请检查局域网后端地址'))
      }
    })
  })
}

export const api = {
  health: () => request('/api/health'),
  config: () => request('/api/config'),
  overview: () => request('/api/dashboard/overview'),
  devices: () => request('/api/devices'),
  telemetry: (devId = DEFAULT_WATCH_ID, limit = 30) => request(`/api/devices/${devId}/telemetry?limit=${limit}`),
  sendCmd: (devId, action, params = {}) => request(`/api/devices/${devId}/cmd`, 'POST', { action, params }),
  events: (status = '', limit = 50) => request(`/api/events?status=${encodeURIComponent(status)}&limit=${limit}`),
  transitionEvent: (eventId, payload) => request(`/api/events/${eventId}/transition`, 'POST', payload),
  simulateFall: (devId = DEFAULT_WATCH_ID) =>
    request('/api/events/simulate', 'POST', { dev_id: devId, auto_gateway_ack: true }),
  baseline: (devId = DEFAULT_WATCH_ID) => request(`/api/ai/baseline/${devId}`),
  report: (devId = DEFAULT_WATCH_ID, period = 'daily') => request(`/api/ai/report/${devId}?period=${period}`),
  generateAiReport: (focus = 'daily', question = '', devId = DEFAULT_WATCH_ID) =>
    request('/api/ai/generate', 'POST', { dev_id: devId, focus, question })
}

export function fmtTime(ms) {
  if (!ms) return '--'
  const d = new Date(ms)
  const pad = n => (n < 10 ? '0' + n : '' + n)
  return `${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`
}

// 全局 WebSocket 实时推送客户端（断线自动重连）
class RealtimeClient {
  constructor() {
    this.connected = false
    this.task = null
    this.timer = null
    this.listeners = new Set()
  }

  subscribe(fn) {
    this.listeners.add(fn)
    return () => this.listeners.delete(fn)
  }

  _notify(msg) {
    this.listeners.forEach(fn => {
      try { fn(msg) } catch (e) {}
    })
  }

  connect() {
    if (this.timer) {
      clearTimeout(this.timer)
      this.timer = null
    }
    const wsUrl = getApiBase().replace(/^http/i, 'ws') + '/ws/realtime'
    try {
      this.task = uni.connectSocket({ url: wsUrl, complete: () => {} })
      this.task.onOpen(() => {
        this.connected = true
        this._notify({ type: '_ws_state', connected: true })
      })
      this.task.onMessage(res => {
        try {
          const msg = JSON.parse(res.data)
          if (msg.type === 'event_created' && typeof uni.vibrateLong === 'function') {
            uni.vibrateLong({})
          }
          this._notify(msg)
        } catch (e) {}
      })
      this.task.onClose(() => {
        this.connected = false
        this._notify({ type: '_ws_state', connected: false })
        this.timer = setTimeout(() => this.connect(), 3000)
      })
      this.task.onError(() => {
        this.connected = false
        this._notify({ type: '_ws_state', connected: false })
      })
    } catch (e) {
      this.timer = setTimeout(() => this.connect(), 3000)
    }
  }

  reconnect() {
    try {
      if (this.task) this.task.close({})
    } catch (e) {}
    this.connected = false
    setTimeout(() => this.connect(), 300)
  }
}

export const realtime = new RealtimeClient()
