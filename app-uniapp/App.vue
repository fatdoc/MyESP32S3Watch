<script>
import { realtime } from './utils/api.js'

export default {
  onLaunch() {
    realtime.connect()
  },
  onShow() {
    if (!realtime.connected) {
      realtime.connect()
    }
  }
}
</script>

<style>
page {
  background-color: #0b1220;
  color: #e2e8f0;
  font-family: -apple-system, BlinkMacSystemFont, "PingFang SC", "Microsoft YaHei", sans-serif;
}
.page-pad {
  padding: 24rpx 24rpx 48rpx;
}
.card {
  background-color: #131c31;
  border: 1px solid #263554;
  border-radius: 24rpx;
  padding: 26rpx;
  margin-bottom: 24rpx;
}
.card-hd {
  display: flex;
  justify-content: space-between;
  align-items: center;
  margin-bottom: 20rpx;
}
.card-title {
  font-size: 30rpx;
  font-weight: 700;
  color: #ffffff;
}
.card-sub {
  font-size: 22rpx;
  color: #94a3b8;
}
.tag {
  display: inline-block;
  font-size: 22rpx;
  padding: 4rpx 16rpx;
  border-radius: 999rpx;
}
.tag-ok { background: rgba(52, 211, 153, 0.16); color: #34d399; }
.tag-warn { background: rgba(251, 191, 36, 0.16); color: #fbbf24; }
.tag-err { background: rgba(248, 113, 113, 0.16); color: #f87171; }
.tag-blue { background: rgba(56, 189, 248, 0.16); color: #38bdf8; }
.btn-row {
  display: flex;
  gap: 16rpx;
  flex-wrap: wrap;
}
.u-btn {
  flex: 1;
  min-width: 180rpx;
  height: 76rpx;
  line-height: 76rpx;
  text-align: center;
  border-radius: 16rpx;
  font-size: 26rpx;
  font-weight: 600;
  color: #ffffff;
  background-color: #1e293b;
  border: 1px solid #334155;
  padding: 0 20rpx;
}
.u-btn-primary { background-color: #0284c7; border-color: #0284c7; }
.u-btn-danger { background-color: #dc2626; border-color: #dc2626; }
.u-btn-green { background-color: #059669; border-color: #059669; }
</style>
