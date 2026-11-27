/*
 * 手表自带的壁纸上传网页
 *
 * 场景：带手表出门展示时，手表连手机热点，手机浏览器打开 http://<手表IP>/ 就能换壁纸、
 *       改字体颜色。不依赖电脑、不依赖任何云存储。
 *
 * 页面做的事：手机端用 Canvas 把图裁成 240x280 并转成 RGB565（134400 字节），
 *             POST /up 把裸数据发过来；手表直接写 PSRAM + 落盘到 /spiffs/wp.bin。
 *
 * 为什么在手机上转码：手表没开 LVGL 的 JPEG/PNG 解码器，让浏览器干这活最省事。
 */
#include "Inc/web_up.h"
#include "Inc/wallpaper.h"
#include "Inc/tv_video.h"   /* TV_Active：小电视壁纸导入 */
#include "Inc/weather.h"    /* 天气：经纬度下发 + 7 天预报读取 */
#include "Inc/lv_ui.h"      /* 文字+图片消息：lv_ui_msg_image_back / lv_ui_show_message_image */
#include "Inc/iot_cloud.h"   /* 上报间隔读写：IOT_GetReportIntervalSec / IOT_SetReportIntervalSec */
#include "Inc/fall_detect.h"  /* 跌倒报警开关：Fall_GetEnabled / Fall_SetEnabled */

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_spiffs.h"     /* 导入壁纸时落盘到 /spiffs */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/stat.h>

static const char *TAG = "webup";

#define UP_BYTES (240 * 280 * 2)


static const char PAGE_HTML[] =
"<!DOCTYPE html><html><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1,maximum-scale=1'>"
"<title>手表壁纸</title><style>"
"body{font-family:-apple-system,'PingFang SC',sans-serif;margin:0;padding:16px;background:#f5f7fb;color:#111}"
"h1{font-size:17px;margin:4px 0 14px;font-weight:600}"
".box{background:#fff;border-radius:16px;padding:14px;box-shadow:0 2px 12px rgba(0,0,0,.06)}"
"canvas{width:120px;height:140px;border-radius:12px;background:#eef2f7;display:block;margin:0 auto 12px}"
"button{width:100%;padding:12px;border:0;border-radius:12px;font-size:15px;margin-top:10px;font-weight:500}"
".b1{background:#e8eefc;color:#2563eb}.b2{background:#2563eb;color:#fff}.b2:disabled{opacity:.45}"
".s{font-size:12.5px;color:#8a94a6;margin-top:10px;text-align:center;min-height:18px}"
".t{font-size:13px;color:#5b6474;margin:16px 0 8px}"
"#cols{display:flex;gap:12px;justify-content:center;flex-wrap:wrap}"
".sw{width:34px;height:34px;border-radius:50%;border:2px solid #fff;box-shadow:0 1px 5px rgba(0,0,0,.18);cursor:pointer}"
".row{display:flex;justify-content:space-between;align-items:center;margin-top:14px;font-size:13px;color:#5b6474}"
".tg{width:44px;height:26px;border-radius:13px;background:#cbd5e1;position:relative;transition:.2s;cursor:pointer}"
".tg i{position:absolute;top:3px;left:3px;width:20px;height:20px;border-radius:50%;background:#fff;transition:.2s}"
".tg.on{background:#2563eb}.tg.on i{left:21px}"
"</style></head><body>"
"<h1>手表壁纸</h1><div class='box'>"
"<canvas id='c' width='240' height='280'></canvas>"
"<input type='file' id='f' accept='image/*' hidden>"
"<button class='b1' onclick=\"document.getElementById('f').click()\">选择图片</button>"
"<button class='b2' id='up' disabled>上传到手表</button>"
"<div class='s' id='s'>先选一张图</div>"
"<div class='t'>首页字体颜色</div><div id='cols'></div>"
"</div>"
"<div class='box' style='margin-top:14px'>"
"<h1 style='font-size:15px'>小电视壁纸</h1>"
"<input type='file' id='tf' accept='.bin' hidden>"
"<button class='b1' onclick=\"document.getElementById('tf').click()\">"
"选择 .bin 文件</button>"
"<button class='b2' id='tup' disabled>导入到手表</button>"
"<div class='s' id='ts'>选 280×240 的 .bin（wallpaper_all 里那批）</div>"
"<div class='row'><span>画面倒转（往左倒着看）</span><div class='tg' id='tflip'><i></i></div></div>"
"</div><script>"
"var c=document.getElementById('c'),x=c.getContext('2d'),f=document.getElementById('f'),"
"up=document.getElementById('up'),S=document.getElementById('s'),ok=0;"
"f.onchange=function(){var file=f.files[0];if(!file)return;var r=new FileReader();"
"r.onload=function(){var im=new Image();im.onload=function(){"
"var s=Math.max(240/im.width,280/im.height),w=im.width*s,h=im.height*s;"
"x.clearRect(0,0,240,280);x.drawImage(im,(240-w)/2,(280-h)/2,w,h);"
"ok=1;up.disabled=false;S.textContent='已就绪，点上传';};im.src=r.result;};r.readAsDataURL(file);};"
"up.onclick=function(){if(!ok)return;var d=x.getImageData(0,0,240,280).data,b=new Uint8Array(240*280*2);"
"for(var i=0,j=0;i<d.length;i+=4){var v=((d[i]>>3)<<11)|((d[i+1]>>2)<<5)|(d[i+2]>>3);"
"b[j++]=v&255;b[j++]=(v>>8)&255;}"
"S.textContent='上传中…';up.disabled=true;"
"fetch('/up',{method:'POST',body:b}).then(function(r){return r.text().then(function(t){"
"S.textContent=r.ok?'✔ 已换好，看手表屏幕':'失败：'+t;up.disabled=false;});})"
".catch(function(e){S.textContent='失败：'+e.message;up.disabled=false;});};"
"var CS=['1F2937','111827','FFFFFF','2563EB','0F766E','DC2626','F59E0B'];"
"CS.forEach(function(v){var b=document.createElement('div');b.className='sw';"
"b.style.background='#'+v;b.onclick=function(){fetch('/color?c='+v);S.textContent='字体颜色已下发';};"
"document.getElementById('cols').appendChild(b);});"
"var fl=document.getElementById('tflip'),flv=0;"
"function paintFl(){fl.className='tg'+(flv?' on':'');}"
"fl.onclick=function(){flv=flv?0:1;paintFl();"
"fetch('/tv?flip='+flv,{method:'POST'}).then(function(r){if(!r.ok)throw 0;"
"TS.textContent=flv?'✔ 已倒转：往左边倒着看':'✔ 已恢复：往右边倒着看';})"
".catch(function(){flv=flv?0:1;paintFl();TS.textContent='切换失败，重试一下';});};"
"fetch('/tv/list',{cache:'no-store'}).then(function(r){return r.json()})"
".then(function(j){flv=j.flip?1:0;paintFl();}).catch(function(){});"
"var tf=document.getElementById('tf'),tup=document.getElementById('tup'),"
"TS=document.getElementById('ts'),tok=0,tfile=null;"
"tf.onchange=function(){tfile=tf.files[0];if(!tfile)return;tok=1;tup.disabled=false;"
"TS.textContent=tfile.name+'  '+(tfile.size/1048576).toFixed(2)+' MB';};"
"tup.onclick=function(){if(!tok)return;TS.textContent='导入中，约需十几秒…';"
"tup.disabled=true;fetch('/tv',{method:'POST',body:tfile})"
".then(function(r){return r.text().then(function(t){"
"TS.textContent=r.ok?'✔ 已导入并切换':'失败：'+t;tup.disabled=false;});})"
".catch(function(e){TS.textContent='失败：'+e.message;tup.disabled=false;});};"
"</script></body></html>";

/* 允许网页从任意源（file:// 或别的域名）直接访问本机服务 */
static void add_cors(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET,POST,OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
    httpd_resp_set_hdr(req, "Access-Control-Max-Age", "3600");
}

static esp_err_t cors_preflight(httpd_req_t *req)
{
    add_cors(req);
    httpd_resp_set_status(req, "204 No Content");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

static esp_err_t root_get(httpd_req_t *req)
{
    add_cors(req);
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, PAGE_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t up_post(httpd_req_t *req)
{
    add_cors(req);

    if ((int)req->content_len != UP_BYTES) {
        ESP_LOGE(TAG, "上传长度不对: %d（应为 %d）", (int)req->content_len, UP_BYTES);
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "size");
        return ESP_FAIL;
    }

    uint8_t *buf = Wallpaper_UploadBuffer();
    if (buf == NULL) {
        httpd_resp_set_status(req, "500 Internal Error");
        httpd_resp_sendstr(req, "nomem");
        return ESP_FAIL;
    }

    int got = 0;
    while (got < UP_BYTES) {
        int want = UP_BYTES - got;
        if (want > 4096)
            want = 4096;
        int r = httpd_req_recv(req, (char *)buf + got, want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT)
            continue;
        if (r <= 0) {
            ESP_LOGE(TAG, "接收中断于 %d/%d", got, UP_BYTES);
            httpd_resp_set_status(req, "500 Internal Error");
            httpd_resp_sendstr(req, "recv");
            return ESP_FAIL;
        }
        got += r;
    }

    if (!Wallpaper_CommitUpload()) {
        httpd_resp_set_status(req, "500 Internal Error");
        httpd_resp_sendstr(req, "commit");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "手机上传壁纸完成 %d 字节", got);
    httpd_resp_sendstr(req, "ok");
    return ESP_OK;
}


#define TV_MAX_BYTES (2 * 1024 * 1024)   /* 单张上限：实际壁纸 0.15~0.87MB，留足余量 */

static void tv_fs_ensure(void)
{
    /* 没进过小电视时 storage 还没挂载，这里补一次；已挂载会返回 INVALID_STATE，忽略 */
    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = "storage",
        .max_files = 4,
        .format_if_mount_failed = true,
    };
    esp_vfs_spiffs_register(&conf);
}

/* 小电视壁纸导入 / 播放列表管理
 *
 *   POST /tv?slot=03&hold=1   把 body 写到 /spiffs/tv03.bin，暂不续播
 *   POST /tv?commit=1         批量传完，重新扫描列表并开始播
 *   POST /tv?clear=1          删掉全部 tv*.bin（等新的一批上来）
 *   POST /tv                  兼容老调用 = 写 tv1.bin 并立刻播
 *
 * 为什么按 slot 分文件：播放器扫 /spiffs/tv<数字>.bin 顺序播，
 * 一张播完自动换下一张，**不需要手机/网页一直开着**。
 * SPIFFS 写入大约 50~100KB/s，0.3MB 一张要三四秒。 */

/* 出错时先把手上的请求体读干净再回错误码。
 * 不读就直接 send + return，浏览器还在发剩余数据，连接会被关掉/重置，
 * XHR 只能报 network error（网页上显示“连不上”），看不到真正的 507/500。 */
static void tv_drain_body(httpd_req_t *req, int remain)
{
    static char sink[512];
    while (remain > 0) {
        int want = remain > (int)sizeof(sink) ? (int)sizeof(sink) : remain;
        int r = httpd_req_recv(req, sink, want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            vTaskDelay(pdMS_TO_TICKS(10));   /* 让出 CPU，别空转 */
            continue;
        }
        if (r <= 0)
            break;                  /* 客户端已经断开，别再等 */
        remain -= r;
    }
}

static esp_err_t tv_post(httpd_req_t *req)
{
    add_cors(req);

    char q[64] = {0};
    char slot[8] = {0};
    char v[8] = {0};
    char rot[8] = {0};
    char live[8] = {0};
    char flip[8] = {0};
    bool hold = false, commit = false, clear = false;

    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        httpd_query_key_value(q, "slot", slot, sizeof(slot));
        if (httpd_query_key_value(q, "hold", v, sizeof(v)) == ESP_OK)   hold   = true;
        if (httpd_query_key_value(q, "commit", v, sizeof(v)) == ESP_OK) commit = true;
        if (httpd_query_key_value(q, "clear", v, sizeof(v)) == ESP_OK)  clear  = true;
        httpd_query_key_value(q, "rotate", rot, sizeof(rot));
        httpd_query_key_value(q, "live", live, sizeof(live));
        httpd_query_key_value(q, "flip", flip, sizeof(flip));
    }

    /* ---- 画面倒转（默认关 = 右倒着看，开 = 左倒着看） ---- */
    if (flip[0] != '\0') {
        TV_SetFlip(flip[0] == '1');
        httpd_resp_sendstr(req, "ok");
        return ESP_OK;
    }

    /* ---- 自动轮播开关（默认关 = 只播第一张） ---- */
    if (rot[0] != '\0') {
        TV_SetAutoRotate(rot[0] == '1');
        httpd_resp_sendstr(req, "ok");
        return ESP_OK;
    }

    /* ---- 手机推送模式：写 A/B 槽，不用管 storage 里还有几张 ---- */
    bool is_live   = false;
    int  live_slot = 0;
    if (live[0] != '\0') {
        if (strcmp(live, "off") == 0) {
            TV_LiveMode(-1);
            httpd_resp_sendstr(req, "ok");
            return ESP_OK;
        }
        live_slot = atoi(live);
        if (live_slot != 0 && live_slot != 1) {
            httpd_resp_set_status(req, "400 Bad Request");
            httpd_resp_sendstr(req, "live 只支持 0/1/off");
            return ESP_FAIL;
        }
        is_live = true;
    }

    /* ---- 批量结束：继续播（会重新扫描列表，从第一张开始） ----
     * 先回 "ok" 再恢复播放：TV_Resume() 会起读帧/解码任务，
     * 放在响应前面会把最后一个请求拖慢，手机端容易等到连接失败。 */
    if (commit) {
        bool was_active = TV_Active();
        httpd_resp_sendstr(req, "ok");
        if (was_active) {
            TV_Resume();          /* 已经在播就什么都不做（幂等） */
            ESP_LOGI(TAG, "播放列表已更新，继续播放");
        }
        return ESP_OK;
    }

    /* ---- 清空：删掉全部 tv*.bin ---- */
    if (clear) {
        if (TV_Active() && !TV_Suspend()) {
            httpd_resp_set_status(req, "409 Conflict");
            httpd_resp_sendstr(req, "播放任务没停下来，稍后再试");
            return ESP_FAIL;
        }
        tv_fs_ensure();
        int n = TV_DeleteAllItems();
        ESP_LOGI(TAG, "清空小电视壁纸 %d 张", n);
        httpd_resp_sendstr(req, "ok");
        return ESP_OK;
    }

    /* ---- 上传一张 ---- */
    int total = (int)req->content_len;
    if (total < 64 || total > TV_MAX_BYTES) {
        if (total > 0 && total <= TV_MAX_BYTES)
            tv_drain_body(req, total);
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "大小不对");
        return ESP_FAIL;
    }

    /* ================= 手机推送：整段写 PSRAM，不碰 Flash =================
     * 写 /spiffs 会频繁关 Flash cache，播放器和 LVGL 都会跟着卡；
     * 推送到内存后界面保持流畅。正常写的是「另一槽」，不用停播放。 */
    if (is_live) {
        bool need_suspend = TV_Active() &&
                            (TV_LiveState() == live_slot || TV_LiveSlotBusy(live_slot));
        if (need_suspend && !TV_Suspend()) {
            tv_drain_body(req, total);
            httpd_resp_set_status(req, "409 Conflict");
            httpd_resp_sendstr(req, "播放任务没停下来，稍后再试");
            return ESP_FAIL;
        }
        if (!TV_LiveSlotBegin(live_slot, (uint32_t)total)) {
            tv_drain_body(req, total);
            httpd_resp_set_status(req, "507 Insufficient Storage");
            httpd_resp_sendstr(req, "推送槽忙或内存不够，稍后再试");
            if (need_suspend)
                TV_Resume();
            return ESP_FAIL;
        }

        static char live_buf[4096];
        int got = 0;
        int idle_cnt = 0;
        while (got < total) {
            int want = total - got;
            if (want > (int)sizeof(live_buf))
                want = sizeof(live_buf);
            int r = httpd_req_recv(req, live_buf, want);
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                if (++idle_cnt > 10) {       /* recv 超时 1 秒，约 11 秒没进展 */
                    TV_LiveSlotAbort(live_slot);
                    ESP_LOGE(TAG, "推送接收超时于 %d/%d", got, total);
                    httpd_resp_set_status(req, "500 Internal Error");
                    httpd_resp_sendstr(req, "接收超时");
                    if (need_suspend)
                        TV_Resume();
                    return ESP_FAIL;
                }
                vTaskDelay(pdMS_TO_TICKS(100));
                continue;
            }
            idle_cnt = 0;
            if (r <= 0) {
                TV_LiveSlotAbort(live_slot);
                ESP_LOGE(TAG, "推送接收中断于 %d/%d", got, total);
                httpd_resp_set_status(req, "500 Internal Error");
                httpd_resp_sendstr(req, "接收中断");
                if (need_suspend)
                    TV_Resume();
                return ESP_FAIL;
            }
            if (!TV_LiveSlotWrite(live_slot, (const uint8_t *)live_buf, r)) {
                TV_LiveSlotAbort(live_slot);
                tv_drain_body(req, total - got - r);
                ESP_LOGE(TAG, "推送槽写入失败于 %d/%d", got, total);
                httpd_resp_set_status(req, "507 Insufficient Storage");
                httpd_resp_sendstr(req, "推送槽内存不够");
                if (need_suspend)
                    TV_Resume();
                return ESP_FAIL;
            }
            got += r;
            /* 每小块让出一次 CPU：WiFi 接收/内存拷贝不至于把 LVGL 挤住 */
            vTaskDelay(pdMS_TO_TICKS(1));
        }

        TV_LiveSlotCommit(live_slot);
        ESP_LOGI(TAG, "推送槽 %c 导入完成 %d 字节（PSRAM）", live_slot ? 'B' : 'A', got);
        /* 先回 "ok"，再切播放：播放器在下一段边界才换槽 */
        httpd_resp_sendstr(req, "ok");
        TV_LiveMode(live_slot);
        return ESP_OK;
    }

    /* ================= 烧录到 storage（离线播放） ================= */
    char path[32];
    if (slot[0] != '\0') {
        int n = atoi(slot);
        if (n < 1 || n > 99) {
            tv_drain_body(req, total);
            httpd_resp_set_status(req, "400 Bad Request");
            httpd_resp_sendstr(req, "slot 只支持 1~99");
            return ESP_FAIL;
        }
        snprintf(path, sizeof(path), "/spiffs/tv%02d.bin", n);
    } else {
        snprintf(path, sizeof(path), "/spiffs/tv1.bin");
    }

    bool need_suspend = TV_Active();
    if (need_suspend && !TV_Suspend()) {
        tv_drain_body(req, total);
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "播放任务没停下来，稍后再试");
        return ESP_FAIL;
    }

    tv_fs_ensure();

    /* 空间检查：覆盖同名文件时它占的地方会先还回来，所以要把旧文件大小算进余量 */
    size_t ptotal = 0, pused = 0;
    if (esp_spiffs_info("storage", &ptotal, &pused) == ESP_OK && ptotal > 0) {
        struct stat st;
        size_t old = (stat(path, &st) == 0) ? (size_t)st.st_size : 0;
        size_t freeb = (ptotal > pused ? ptotal - pused : 0) + old;
        if ((size_t)total > freeb) {
            tv_drain_body(req, total);       /* 先把 body 收完，手机才能看到 507 */
            ESP_LOGW(TAG, "空间不够：要 %d，只有 %u", total, (unsigned)freeb);
            httpd_resp_set_status(req, "507 Insufficient Storage");
            httpd_resp_sendstr(req, "手表放不下了，少选几张");
            if (!hold)
                TV_Resume();
            return ESP_FAIL;
        }
    }

    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        tv_drain_body(req, total);
        httpd_resp_set_status(req, "500 Internal Error");
        httpd_resp_sendstr(req, "打不开文件");
        if (!hold)
            TV_Resume();
        return ESP_FAIL;
    }

    static char buf[4096];
    int got = 0;
    int idle_cnt = 0;                    /* 连续收不到数据的次数：太久说明真断了 */
    while (got < total) {
        int want = total - got;
        if (want > (int)sizeof(buf))
            want = sizeof(buf);
        int r = httpd_req_recv(req, buf, want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            /* 收包超时：大概率是播放器解码/刷屏在抢 CPU，让出时间片再等，
             * 而不是空转 continue。连续 60 秒没进展才判死链。 */
            if (++idle_cnt > 600) {      /* 约 60 秒（每次 delay 100ms） */
                fclose(f);
                remove(path);
                ESP_LOGE(TAG, "接收超时于 %d/%d", got, total);
                httpd_resp_set_status(req, "500 Internal Error");
                httpd_resp_sendstr(req, "接收超时");
                if (!hold)
                    TV_Resume();
                return ESP_FAIL;
            }
            vTaskDelay(pdMS_TO_TICKS(100));   /* 让出 CPU 给播放器，别死等 */
            continue;
        }
        idle_cnt = 0;
        if (r <= 0) {
            fclose(f);
            remove(path);
            ESP_LOGE(TAG, "壁纸接收中断于 %d/%d", got, total);
            httpd_resp_set_status(req, "500 Internal Error");
            httpd_resp_sendstr(req, "接收中断");
            if (!hold)
                TV_Resume();
            return ESP_FAIL;
        }
        if (fwrite(buf, 1, (size_t)r, f) != (size_t)r) {
            /* 写失败（Flash 满 / 坏块）：删掉半截文件，别让播放器读到残包 */
            fclose(f);
            remove(path);
            tv_drain_body(req, total - got - r);   /* 收完剩余 body，手机才能看到 507 */
            ESP_LOGE(TAG, "写入失败于 %d/%d，已删除 %s", got, total, path);
            httpd_resp_set_status(req, "507 Insufficient Storage");
            httpd_resp_sendstr(req, "写入失败（空间不够）");
            if (!hold)
                TV_Resume();
            return ESP_FAIL;
        }
        got += r;
        vTaskDelay(pdMS_TO_TICKS(1));    /* 每次写一小块就让出 CPU，SPIFFS 写不独占 */
    }
    if (fclose(f) != 0) {
        remove(path);
        ESP_LOGE(TAG, "%s 关闭失败，已删除", path);
        httpd_resp_set_status(req, "500 Internal Error");
        httpd_resp_sendstr(req, "写入失败");
        if (!hold)
            TV_Resume();
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "%s 导入完成 %d 字节%s", path, got,
             hold ? "（等 commit）" : "（已切换）");
    /* 先回 "ok"，再切播放：切播放可能起任务/解码，别把最后一个响应拖住 */
    httpd_resp_sendstr(req, "ok");
    if (!hold)
        TV_Resume();
    return ESP_OK;
}

/* 手表里现在有哪些壁纸 + storage 用量（网页用来显示「已放 6 段 / 2.1MB」） */
static esp_err_t tv_list_get(httpd_req_t *req)
{
    add_cors(req);

    /* ?brief=1：推送模式每 400ms 轮询用，只回播放进度，不扫目录不开文件系统 */
    char q[48] = {0};
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        char v[8] = {0};
        if (httpd_query_key_value(q, "brief", v, sizeof(v)) == ESP_OK) {
            char b[64];
            snprintf(b, sizeof(b), "{\"live\":%d,\"pos\":%u,\"frames\":%u}",
                     TV_LiveState(), (unsigned)TV_FramePos(), (unsigned)TV_FrameCount());
            httpd_resp_set_type(req, "application/json");
            httpd_resp_set_hdr(req, "Cache-Control", "no-store");
            httpd_resp_sendstr(req, b);
            return ESP_OK;
        }
    }

    tv_fs_ensure();

    tv_item_t items[24];
    int n = TV_ListItems(items, 24);

    size_t ptotal = 0, pused = 0;
    if (esp_spiffs_info("storage", &ptotal, &pused) != ESP_OK)
        ptotal = pused = 0;

    char buf[1024];
    int off = snprintf(buf, sizeof(buf),
                       "{\"total\":%u,\"used\":%u,\"rotate\":%d,\"flip\":%d,\"live\":%d,"
                       "\"pos\":%u,\"frames\":%u,\"files\":[",
                       (unsigned)ptotal, (unsigned)pused, TV_GetAutoRotate() ? 1 : 0,
                       TV_GetFlip() ? 1 : 0,
                       TV_LiveState(), (unsigned)TV_FramePos(), (unsigned)TV_FrameCount());
    for (int i = 0; i < n && off < (int)sizeof(buf) - 64; i++)
        off += snprintf(buf + off, sizeof(buf) - off, "%s{\"n\":\"%s\",\"s\":%u}",
                        i ? "," : "", items[i].name, (unsigned)items[i].size);
    snprintf(buf + off, sizeof(buf) - off, "]}");

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

static esp_err_t color_get(httpd_req_t *req)
{
    add_cors(req);
    char q[16] = {0};
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        char v[8] = {0};
        if (httpd_query_key_value(q, "c", v, sizeof(v)) == ESP_OK) {
            uint32_t rgb = (uint32_t)strtoul(v, NULL, 16);
            Wallpaper_SetTextColor(rgb);
            ESP_LOGI(TAG, "手机下发字体颜色 #%s", v);
        }
    }
    httpd_resp_sendstr(req, "ok");
    return ESP_OK;
}

/* ---------------- 天气：经纬度下发 + 7 天预报读取 ----------------
 *
 *   GET  /weather              → {"lat","lon","city","state","updated","days":[...]}
 *   POST /weather?lat=&lon=&city=  → 存 NVS 并立刻拉一次（网页「保存并获取」）
 *   POST /weather?refresh=1    → 只刷新（网页「刷新」）
 *
 * city 由网页按经纬度反查好再下发（encodeURIComponent 编码，这里 %XX 解码），
 * 手表自己不做地理编码，只存 NVS 并在天气页显示。
 *
 * state：0 没数据 / 1 正在拉 / 2 有数据 / 3 WiFi 没连 / 4 请求失败 / 5 解析失败，
 * 和 Inc/weather.h 的 wx_state_t 一一对应，网页直接按数字取文案。
 */

static int wx_hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* "%E4%B8%8A%E6%B5%B7" → "上海"；顺手把 '+' 还原成空格 */
static void wx_url_decode(const char *src, char *dst, size_t dst_len)
{
    size_t o = 0;
    for (size_t i = 0; src[i] != '\0' && o + 1 < dst_len; i++) {
        if (src[i] == '%' && src[i + 1] != '\0' && src[i + 2] != '\0') {
            int hi = wx_hexval(src[i + 1]);
            int lo = wx_hexval(src[i + 2]);
            if (hi >= 0 && lo >= 0) {
                dst[o++] = (char)((hi << 4) | lo);
                i += 2;
                continue;
            }
        }
        dst[o++] = (src[i] == '+') ? ' ' : src[i];
    }
    dst[o] = '\0';
}

static esp_err_t weather_get(httpd_req_t *req)
{
    add_cors(req);

    float lat = 0.0f, lon = 0.0f;
    Weather_GetLocation(&lat, &lon);

    char city[WX_CITY_MAX] = "";
    Weather_GetCity(city, sizeof(city));

    wx_day_t d[WX_DAYS];
    int n = Weather_GetDays(d, WX_DAYS);

    char buf[1024];
    int off = snprintf(buf, sizeof(buf),
                       "{\"lat\":%.4f,\"lon\":%.4f,\"city\":\"%s\",\"state\":%d,\"updated\":%u,\"days\":[",
                       lat, lon, city, (int)Weather_State(), (unsigned)Weather_UpdatedAt());
    for (int i = 0; i < n && off < (int)sizeof(buf) - 96; i++)
        off += snprintf(buf + off, sizeof(buf) - off,
                        "%s{\"date\":\"%s\",\"code\":%d,\"tmax\":%.1f,\"tmin\":%.1f}",
                        i ? "," : "", d[i].date, d[i].code, d[i].tmax, d[i].tmin);
    snprintf(buf + off, sizeof(buf) - off, "]}");

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

static esp_err_t weather_post(httpd_req_t *req)
{
    add_cors(req);

    char q[192] = {0};
    char la[16] = {0}, lo[16] = {0}, rf[8] = {0}, city_url[120] = {0};

    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        bool has_lat = (httpd_query_key_value(q, "lat", la, sizeof(la)) == ESP_OK);
        bool has_lon = (httpd_query_key_value(q, "lon", lo, sizeof(lo)) == ESP_OK);
        httpd_query_key_value(q, "city", city_url, sizeof(city_url));
        httpd_query_key_value(q, "refresh", rf, sizeof(rf));

        if (city_url[0] != '\0') {
            char dec[96];
            wx_url_decode(city_url, dec, sizeof(dec));
            Weather_SetCity(dec);
            ESP_LOGI(TAG, "网页下发城市：%s", dec);
        }

        if (has_lat && has_lon) {
            float lat = strtof(la, NULL);
            float lon = strtof(lo, NULL);
            if (lat < -90.0f || lat > 90.0f || lon < -180.0f || lon > 180.0f) {
                httpd_resp_set_status(req, "400 Bad Request");
                httpd_resp_sendstr(req, "lat/lon out of range");
                return ESP_FAIL;
            }
            Weather_SetLocation(lat, lon);   /* 内部会存 NVS 并触发出一次刷新 */
            ESP_LOGI(TAG, "网页设置天气位置 %.4f, %.4f", lat, lon);
            httpd_resp_sendstr(req, "ok");
            return ESP_OK;
        }

        if (city_url[0] != '\0' || rf[0] != '\0') {
            if (rf[0] != '\0')
                Weather_Refresh(true);
            httpd_resp_sendstr(req, "ok");
            return ESP_OK;
        }
    }

    /* 什么都不带也当成“刷新一次”，方便手搓测试 */
    Weather_Refresh(true);
    httpd_resp_sendstr(req, "ok");
    return ESP_OK;
}

/* ---------------- 文字 + 图片消息（手机网页直传，和壁纸一样走同一 WiFi） ----------------
 *
 *   POST /msg           body = u16(小端) 文字字节数 + 文字(UTF-8)
 *   POST /msg?img=1     body 后面再接 160×90 RGB565（28800 字节）
 *
 * 文字为什么放 body：中文 URL 编码后一个字 9 字节，512 字要 4.6KB，塞不进请求行。
 * 图片尺寸固定（LV_MSG_IMG_W × LV_MSG_IMG_H），每次字节数一致，固件不需要协商宽高。
 * 手表弹窗里文字在上、图片在下，内容超出时可以上下滑动。
 */
static int msg_read_exact(httpd_req_t *req, char *buf, int len)
{
    int got = 0;
    while (got < len) {
        int r = httpd_req_recv(req, buf + got, len - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT)
            continue;
        if (r <= 0)
            break;
        got += r;
    }
    return got;
}

static esp_err_t msg_post(httpd_req_t *req)
{
    add_cors(req);

    bool with_img = false;
    char q[24] = {0};
    char v[8] = {0};
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
        httpd_query_key_value(q, "img", v, sizeof(v)) == ESP_OK)
        with_img = (v[0] == '1');

    unsigned char hdr[2] = { 0, 0 };
    if (msg_read_exact(req, (char *)hdr, 2) != 2) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "bad header");
        return ESP_FAIL;
    }
    int tlen = hdr[0] | (hdr[1] << 8);
    if (tlen < 0 || tlen >= 2048) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "text too long");
        return ESP_FAIL;
    }

    char text[2048];
    if (tlen > 0 && msg_read_exact(req, text, tlen) != tlen) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "text truncated");
        return ESP_FAIL;
    }
    text[tlen] = '\0';

    if (with_img) {
        int cap = 0;
        uint8_t *dst = lv_ui_msg_image_back(&cap);
        if (dst == NULL) {
            httpd_resp_set_status(req, "500 Internal Error");
            httpd_resp_sendstr(req, "nomem");
            return ESP_FAIL;
        }
        if (msg_read_exact(req, (char *)dst, cap) != cap) {
            httpd_resp_set_status(req, "400 Bad Request");
            httpd_resp_sendstr(req, "image truncated");
            return ESP_FAIL;
        }
        lv_ui_show_message_image(text);
    } else {
        lv_ui_show_message(text);
    }

    ESP_LOGI(TAG, "网页消息：%d 字节文字%s", tlen, with_img ? " + 1 张图" : "");
    httpd_resp_sendstr(req, "ok");
    return ESP_OK;
}

/* ---------------- 属性上报间隔（秒）：网页「设备设置」里改 ----------------
 *
 *   GET  /interval            → {"sec":30}
 *   POST /interval?sec=60     → 存 NVS 并让上报任务下一轮就用新间隔（5~300）
 */
static esp_err_t interval_get(httpd_req_t *req)
{
    add_cors(req);

    char buf[40];
    snprintf(buf, sizeof(buf), "{\"sec\":%d}", IOT_GetReportIntervalSec());

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

static esp_err_t interval_post(httpd_req_t *req)
{
    add_cors(req);

    char q[48] = { 0 };
    char sec_s[16] = { 0 };

    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK ||
        httpd_query_key_value(q, "sec", sec_s, sizeof(sec_s)) != ESP_OK) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "missing sec");
        return ESP_FAIL;
    }

    int sec = atoi(sec_s);
    if (sec < 5 || sec > 300) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "sec out of range 5..300");
        return ESP_FAIL;
    }

    IOT_SetReportIntervalSec(sec);
    ESP_LOGI(TAG, "网页设置上报间隔 %d 秒", sec);
    httpd_resp_sendstr(req, "ok");
    return ESP_OK;
}

/* ---------------- 跌倒报警开关：网页「设备设置」里控制 ----------------
 *
 *   GET  /fall          → {"en":1}   1=开 0=关
 *   POST /fall?en=0|1   → 存 NVS，立即生效（关掉时顺手停掉正在响的报警）
 */
static esp_err_t fall_get(httpd_req_t *req)
{
    add_cors(req);

    char buf[24];
    snprintf(buf, sizeof(buf), "{\"en\":%d}", Fall_GetEnabled() ? 1 : 0);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

static esp_err_t fall_post(httpd_req_t *req)
{
    add_cors(req);

    char q[32] = { 0 };
    char v[8]  = { 0 };

    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK ||
        httpd_query_key_value(q, "en", v, sizeof(v)) != ESP_OK) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "missing en");
        return ESP_FAIL;
    }
    if (v[0] != '0' && v[0] != '1') {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "en must be 0 or 1");
        return ESP_FAIL;
    }

    Fall_SetEnabled(v[0] == '1');
    ESP_LOGI(TAG, "网页设置跌倒报警：%s", (v[0] == '1') ? "开" : "关");
    httpd_resp_sendstr(req, "ok");
    return ESP_OK;
}

void WebUp_Start(void)
{
    static httpd_handle_t srv = NULL;
    if (srv != NULL)
        return;

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.stack_size = 16384;              /* 上传 0.4MB 时 8KB 栈偏紧，加大避免溢出 */
    cfg.max_uri_handlers = 24;
    cfg.lru_purge_enable = true;
    /* 默认 HTTP 任务优先级 5，上传时会一直抢在 UI（优先级 1）前面。
     * 这里降到 1，和 UI 轮流跑；推送数据已改成写 PSRAM，不再长时间关 Flash cache。 */
    cfg.task_priority = 1;
    /* 收包超时：设成 1 秒。避免推送时播放器抢 CPU 导致 httpd_req_recv 无限阻塞；
     * 超时后走重试，而不是被底层 socket 直接判成「连接断开」。 */
    cfg.recv_wait_timeout = 1;
    cfg.send_wait_timeout = 1;

    if (httpd_start(&srv, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "HTTP 服务启动失败");
        srv = NULL;
        return;
    }

    static const httpd_uri_t u_root  = { .uri = "/",         .method = HTTP_GET,  .handler = root_get    };
    static const httpd_uri_t u_list  = { .uri = "/tv/list", .method = HTTP_GET,  .handler = tv_list_get };
    static const httpd_uri_t u_up    = { .uri = "/up",    .method = HTTP_POST, .handler = up_post   };
    static const httpd_uri_t u_tv    = { .uri = "/tv",    .method = HTTP_POST, .handler = tv_post   };
    static const httpd_uri_t u_color = { .uri = "/color", .method = HTTP_GET,  .handler = color_get };
    static const httpd_uri_t u_wx    = { .uri = "/weather", .method = HTTP_GET,  .handler = weather_get };
    static const httpd_uri_t u_wx_p  = { .uri = "/weather", .method = HTTP_POST, .handler = weather_post };
    static const httpd_uri_t u_msg   = { .uri = "/msg",   .method = HTTP_POST, .handler = msg_post   };
    static const httpd_uri_t u_iv    = { .uri = "/interval", .method = HTTP_GET,  .handler = interval_get };
    static const httpd_uri_t u_iv_p  = { .uri = "/interval", .method = HTTP_POST, .handler = interval_post };
    static const httpd_uri_t u_fall  = { .uri = "/fall",     .method = HTTP_GET,  .handler = fall_get };
    static const httpd_uri_t u_fall_p= { .uri = "/fall",     .method = HTTP_POST, .handler = fall_post };
    /* 通配路径在 esp_http_server 里匹配不上，必须给需要预检的路径单独注册 OPTIONS */
    static const httpd_uri_t u_opt_up = { .uri = "/up",   .method = HTTP_OPTIONS, .handler = cors_preflight };
    static const httpd_uri_t u_opt_tv = { .uri = "/tv",   .method = HTTP_OPTIONS, .handler = cors_preflight };
    static const httpd_uri_t u_opt_list = { .uri = "/tv/list", .method = HTTP_OPTIONS, .handler = cors_preflight };
    static const httpd_uri_t u_opt_wx = { .uri = "/weather", .method = HTTP_OPTIONS, .handler = cors_preflight };
    static const httpd_uri_t u_opt_msg = { .uri = "/msg", .method = HTTP_OPTIONS, .handler = cors_preflight };
    static const httpd_uri_t u_opt_iv = { .uri = "/interval", .method = HTTP_OPTIONS, .handler = cors_preflight };
    static const httpd_uri_t u_opt_fall = { .uri = "/fall",   .method = HTTP_OPTIONS, .handler = cors_preflight };

    httpd_register_uri_handler(srv, &u_root);
    httpd_register_uri_handler(srv, &u_up);
    httpd_register_uri_handler(srv, &u_tv);
    httpd_register_uri_handler(srv, &u_list);
    httpd_register_uri_handler(srv, &u_color);
    httpd_register_uri_handler(srv, &u_wx);
    httpd_register_uri_handler(srv, &u_wx_p);
    httpd_register_uri_handler(srv, &u_msg);
    httpd_register_uri_handler(srv, &u_iv);
    httpd_register_uri_handler(srv, &u_iv_p);
    httpd_register_uri_handler(srv, &u_fall);
    httpd_register_uri_handler(srv, &u_fall_p);
    httpd_register_uri_handler(srv, &u_opt_up);
    httpd_register_uri_handler(srv, &u_opt_tv);
    httpd_register_uri_handler(srv, &u_opt_list);
    httpd_register_uri_handler(srv, &u_opt_wx);
    httpd_register_uri_handler(srv, &u_opt_msg);
    httpd_register_uri_handler(srv, &u_opt_iv);
    httpd_register_uri_handler(srv, &u_opt_fall);

    ESP_LOGI(TAG, "手机换壁纸页面已就绪：连同一 WiFi 后访问 http://<手表IP>/");
}
