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
  background-color: #f3f6fa;
  color: #0f172a;
  font-family: -apple-system, BlinkMacSystemFont, "PingFang SC", "Microsoft YaHei", sans-serif;
}
.page-pad {
  padding: 20rpx 28rpx 60rpx;
}
.card {
  background-color: #ffffff;
  border-radius: 32rpx;
  padding: 28rpx;
  margin-bottom: 24rpx;
  box-shadow: 0 10rpx 36rpx rgba(15, 23, 42, 0.05);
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
  color: #0f172a;
}
.card-sub {
  font-size: 22rpx;
  color: #94a3b8;
}
.tag {
  display: inline-block;
  font-size: 22rpx;
  font-weight: 600;
  padding: 6rpx 18rpx;
  border-radius: 999rpx;
}
.tag-ok { background: #dcfce7; color: #15803d; }
.tag-warn { background: #fef3c7; color: #b45309; }
.tag-err { background: #ffe4e6; color: #be123c; }
.tag-blue { background: #e0f2fe; color: #0369a1; }
.btn-row {
  display: flex;
  gap: 16rpx;
  flex-wrap: wrap;
}
.u-btn {
  flex: 1;
  min-width: 180rpx;
  height: 78rpx;
  line-height: 78rpx;
  text-align: center;
  border-radius: 22rpx;
  font-size: 26rpx;
  font-weight: 700;
  color: #334155;
  background-color: #f1f5f9;
  padding: 0 20rpx;
}
.u-btn-primary { background-color: #0d9488; color: #ffffff; }
.u-btn-blue { background-color: #0284c7; color: #ffffff; }
.u-btn-danger { background-color: #e11d48; color: #ffffff; }
</style>
