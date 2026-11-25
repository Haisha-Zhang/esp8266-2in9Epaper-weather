/* Includes ------------------------------------------------------------------*/
#include <ESP8266WiFi.h>
#include <time.h>
#include "DEV_Config.h"
#include "EPD.h"
#include "GUI_Paint.h"
#include "WeatherFont.h"
#include "WiFiConfig.h"
#include <stdlib.h>
#include <pgmspace.h>

/* Debug ---------------------------------------------------------------------*/
#define WEATHER_DEBUG 1
#if WEATHER_DEBUG
#define WLOG(...) Serial.printf(__VA_ARGS__)
#else
#define WLOG(...) do {} while (0)
#endif

/* Weather -------------------------------------------------------------------*/
struct WeatherData {
  bool valid;
  float temp;
  float feels;
  float humidity;
  float wind;
  float windDir;
  float tmin;
  float tmax;
  int code;
};

static WeatherData weather = {false, 0, 0, 0, 0, 0, 0, 0, 3};
static UBYTE *BlackImage = NULL;
static unsigned long lastWeatherFetchMs = 0;
static int lastRenderedMinute = -1;
static int lastFullRefreshMinute = -1;
static uint8_t weatherFailCount = 0;
static bool wifiInitialized = false;

#define WEATHER_INTERVAL_MS     (30UL * 60UL * 1000UL)
#define FULL_REFRESH_MINUTE     10
#define WIFI_HARD_RETRY_MS      (45UL * 1000UL)
#define WEATHER_FAST_RETRY_MS   (10UL * 1000UL)
#define WEATHER_RETRY_MS        (30UL * 1000UL)
#define WEATHER_DNS_TIMEOUT_MS  10000UL

static const char *WEATHER_HOST = "api.open-meteo.com";
static const char *WEEKDAYS[] = {"日", "一", "二", "三", "四", "五", "六"};

/* Font drawing --------------------------------------------------------------*/
static void DrawStringCN(int x, int y, const char *text, cFONT *font, UWORD foreground, UWORD background)
{
  const unsigned char *p = (const unsigned char *)text;

  while (*p != 0) {
    const unsigned char *matrix = NULL;
    int advance;

    if (*p < 0x80) {
      for (uint16_t n = 0; n < font->size; n++) {
        if (*p == pgm_read_byte(&font->table[n].index[0])) {
          matrix = (const unsigned char *)font->table[n].matrix;
          break;
        }
      }
      advance = font->ASCII_Width;
      p += 1;
    } else {
      for (uint16_t n = 0; n < font->size; n++) {
        if (*p == pgm_read_byte(&font->table[n].index[0]) &&
            *(p + 1) == pgm_read_byte(&font->table[n].index[1]) &&
            *(p + 2) == pgm_read_byte(&font->table[n].index[2])) {
          matrix = (const unsigned char *)font->table[n].matrix;
          break;
        }
      }
      advance = font->Width;
      p += 3;
    }

    if (matrix != NULL) {
      uint16_t bytesPerRow = (font->Width + 7) / 8;
      for (int j = 0; j < font->Height; j++) {
        for (int i = 0; i < font->Width; i++) {
          unsigned char bits = pgm_read_byte(matrix + j * bytesPerRow + (i >> 3));
          if (bits & (0x80 >> (i & 7))) {
            Paint_SetPixel(x + i, y + j, foreground);
          } else {
            Paint_SetPixel(x + i, y + j, background);
          }
        }
      }
    }
    x += advance;
  }
}

static const ClockGlyphInfo *FindClockGlyph(char c)
{
  for (uint8_t i = 0; i < ClockGlyphCount; i++) {
    if (ClockGlyphs[i].ch == c) {
      return &ClockGlyphs[i];
    }
  }
  return NULL;
}

static void DrawClockString(int x, int y, const char *text)
{
  while (*text != 0) {
    const ClockGlyphInfo *glyph = FindClockGlyph(*text);
    if (glyph != NULL) {
      for (int j = 0; j < CLOCK_GLYPH_H; j++) {
        for (int i = 0; i < CLOCK_GLYPH_W; i++) {
          uint8_t bits = pgm_read_byte(glyph->data + j * CLOCK_GLYPH_BPR + (i >> 3));
          if (bits & (0x80 >> (i & 7))) {
            Paint_SetPixel(x + i, y + j, BLACK);
          }
        }
      }
      x += glyph->advance;
    } else {
      x += 14;
    }
    text++;
  }
}

/* Weather helpers -----------------------------------------------------------*/
static const char *WeatherText(int code)
{
  if (code == 0 || code == 1) return "晴";
  if (code == 2) return "多云";
  if (code == 3) return "阴";
  if (code == 45 || code == 48) return "雾";
  if (code >= 51 && code <= 55) return "毛毛雨";
  if (code == 56 || code == 57) return "冻雨";
  if (code == 61) return "小雨";
  if (code == 63) return "中雨";
  if (code == 65) return "大雨";
  if (code == 66 || code == 67) return "冻雨";
  if (code == 71) return "小雪";
  if (code == 73) return "中雪";
  if (code == 75) return "大雪";
  if (code == 77) return "阵雪";
  if (code == 80 || code == 81 || code == 82) return "阵雨";
  if (code == 85 || code == 86) return "阵雪";
  if (code >= 95) return "雷阵雨";
  return "多云";
}

static const char *WindDir(float deg)
{
  static const char *dirs[] = {"北", "东北", "东", "东南", "南", "西南", "西", "西北"};
  int idx = ((int)((deg + 22.5f) / 45.0f)) % 8;
  if (idx < 0) idx += 8;
  return dirs[idx];
}

static void DrawWeatherIcon(int x, int y, int code)
{
  Paint_ClearWindows(x, y, x + 40, y + 38, WHITE);

  bool sun = false, cloud = false, rain = false, snow = false, thunder = false, fog = false;

  if (code == 0 || code == 1) {
    sun = true;
  } else if (code == 2) {
    sun = true;
    cloud = true;
  } else if (code == 3) {
    cloud = true;
  } else if (code == 45 || code == 48) {
    fog = true;
  } else if (code >= 51 && code <= 67) {
    cloud = true;
    rain = true;
  } else if (code >= 71 && code <= 77) {
    cloud = true;
    snow = true;
  } else if (code >= 80 && code <= 82) {
    cloud = true;
    rain = true;
  } else if (code >= 85 && code <= 86) {
    cloud = true;
    snow = true;
  } else if (code >= 95) {
    cloud = true;
    thunder = true;
  } else {
    cloud = true;
  }

  if (sun) {
    int cx = x + 20;
    int cy = y + 12;
    const int dx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
    const int dy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    Paint_DrawCircle(cx, cy, 6, BLACK, DOT_PIXEL_1X1, DRAW_FILL_FULL);
    for (int i = 0; i < 8; i++) {
      Paint_DrawLine(cx + dx[i] * 9, cy + dy[i] * 9,
                     cx + dx[i] * 13, cy + dy[i] * 13,
                     BLACK, DOT_PIXEL_1X1, LINE_STYLE_SOLID);
    }
  }

  if (cloud) {
    Paint_DrawCircle(x + 13, y + 18, 6, BLACK, DOT_PIXEL_1X1, DRAW_FILL_FULL);
    Paint_DrawCircle(x + 21, y + 14, 8, BLACK, DOT_PIXEL_1X1, DRAW_FILL_FULL);
    Paint_DrawCircle(x + 30, y + 18, 6, BLACK, DOT_PIXEL_1X1, DRAW_FILL_FULL);
    Paint_DrawRectangle(x + 12, y + 17, x + 32, y + 24, BLACK, DOT_PIXEL_1X1, DRAW_FILL_FULL);
  }

  if (rain) {
    for (int i = 0; i < 3; i++) {
      int rx = x + 14 + i * 7;
      Paint_DrawLine(rx, y + 27, rx - 2, y + 32, BLACK, DOT_PIXEL_1X1, LINE_STYLE_SOLID);
    }
  }

  if (snow) {
    for (int i = 0; i < 3; i++) {
      int sx = x + 14 + i * 7;
      Paint_DrawLine(sx - 2, y + 29, sx + 2, y + 29, BLACK, DOT_PIXEL_1X1, LINE_STYLE_SOLID);
      Paint_DrawLine(sx, y + 27, sx, y + 31, BLACK, DOT_PIXEL_1X1, LINE_STYLE_SOLID);
    }
  }

  if (thunder) {
    Paint_DrawLine(x + 22, y + 24, x + 17, y + 30, BLACK, DOT_PIXEL_1X1, LINE_STYLE_SOLID);
    Paint_DrawLine(x + 17, y + 30, x + 22, y + 29, BLACK, DOT_PIXEL_1X1, LINE_STYLE_SOLID);
    Paint_DrawLine(x + 22, y + 29, x + 18, y + 35, BLACK, DOT_PIXEL_1X1, LINE_STYLE_SOLID);
  }

  if (fog) {
    Paint_DrawLine(x + 8, y + 12, x + 32, y + 12, BLACK, DOT_PIXEL_1X1, LINE_STYLE_SOLID);
    Paint_DrawLine(x + 6, y + 18, x + 34, y + 18, BLACK, DOT_PIXEL_1X1, LINE_STYLE_SOLID);
    Paint_DrawLine(x + 10, y + 24, x + 30, y + 24, BLACK, DOT_PIXEL_1X1, LINE_STYLE_SOLID);
  }
}

/* Network -------------------------------------------------------------------*/
static bool StartWiFi(bool forceReset = false)
{
  if (WiFi.status() == WL_CONNECTED) {
    return true;
  }

  if (!wifiInitialized || forceReset) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setOutputPower(14.0f); // 降低发射峰值电流，防止墨水屏刷新时电源跌落导致Wi-Fi掉线
    WiFi.setSleepMode(WIFI_NONE_SLEEP);
    WiFi.setAutoReconnect(true);
    if (forceReset) {
      WiFi.disconnect(false);
      delay(200);
    }
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    wifiInitialized = true;
    WLOG("wifi: begin ssid=%s\n", WIFI_SSID);
  }

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(250);
  }

  int status = WiFi.status();
  WLOG("wifi: status=%d connected=%d ip=%s\n", status, status == WL_CONNECTED,
       WiFi.localIP().toString().c_str());
  return status == WL_CONNECTED;
}

static void SyncTime(unsigned long maxWaitMs = 5000)
{
  configTime(8 * 3600, 0, "ntp.aliyun.com", "cn.pool.ntp.org", "pool.ntp.org");

  unsigned long start = millis();
  while (time(nullptr) < 1600000000UL && millis() - start < maxWaitMs) {
    delay(250);
  }
}

static bool ExtractNumber(const String &s, int start, int end, const char *key, float &out)
{
  int p = s.indexOf(key, start);
  if (p < 0 || p >= end) {
    return false;
  }
  p += strlen(key);
  while (p < end && s[p] == ' ') {
    p++;
  }
  int e = p;
  while (e < end) {
    char c = s[e];
    if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E') {
      e++;
    } else {
      break;
    }
  }
  if (e == p) {
    return false;
  }
  out = s.substring(p, e).toFloat();
  return true;
}

static bool ResolveWeatherHost(IPAddress &ip)
{
  for (int attempt = 0; attempt < 3; attempt++) {
    unsigned long start = millis();
    if (WiFi.hostByName(WEATHER_HOST, ip, WEATHER_DNS_TIMEOUT_MS)) {
      WLOG("weather: dns %s (%lums)\n", ip.toString().c_str(), millis() - start);
      return true;
    }
    WLOG("weather: dns failed try %d (%lums)\n", attempt + 1, millis() - start);
    delay(400);
  }
  return false;
}

static bool FetchWeather()
{
  if (WiFi.status() != WL_CONNECTED) {
    return false;
  }

  WiFiClient client;
  client.setTimeout(10000);
  client.setNoDelay(true);

  IPAddress ip;
  if (!ResolveWeatherHost(ip)) {
    return false;
  }

  WLOG("weather: connecting %s:80 ...\n", ip.toString().c_str());
  bool connected = false;
  for (int attempt = 0; attempt < 3; attempt++) {
    if (client.connect(ip, 80)) {
      connected = true;
      break;
    }
    WLOG("weather: tcp connect failed try %d\n", attempt + 1);
    delay(400);
  }
  if (!connected) {
    return false;
  }
  WLOG("weather: connected\n");

  String path =
    "/v1/forecast?latitude=31.2304&longitude=121.4737"
    "&current=temperature_2m,relative_humidity_2m,apparent_temperature,weather_code,wind_speed_10m,wind_direction_10m"
    "&daily=temperature_2m_max,temperature_2m_min,weather_code"
    "&timezone=Asia%2FShanghai&forecast_days=1";

  // 使用 HTTP/1.1 并添加 User-Agent，防止 CDN 对裸 HTTP/1.0 静默断连返回 0 字节
  String req = String("GET ") + path + " HTTP/1.1\r\n" +
               "Host: " + WEATHER_HOST + "\r\n" +
               "User-Agent: ESP8266Weather/1.0\r\n" +
               "Accept: application/json\r\n" +
               "Connection: close\r\n\r\n";
  client.print(req);
  client.flush();

  String response;
  response.reserve(1400);
  unsigned long start = millis();
  bool gotData = false;

  // 给予充足的境外链路首字节等待时间（最多 12 秒）
  while (millis() - start < 12000) {
    while (client.available()) {
      response += (char)client.read();
      gotData = true;
      start = millis(); // 收到数据后重置空闲超时
    }
    if (!client.connected() && !client.available()) {
      if (gotData || millis() - start > 1000) {
        break;
      }
    }
    delay(10);
  }
  client.stop();

  WLOG("weather: resp len=%u\n", response.length());
  int headerEnd = response.indexOf("\r\n\r\n");
  if (headerEnd < 0 || response.indexOf("200 OK") < 0) {
    WLOG("weather: bad header headerEnd=%d\n", headerEnd);
    return false;
  }
  String body = response.substring(headerEnd + 4);

  int cs = body.indexOf("\"current\":{");
  if (cs < 0) {
    WLOG("weather: no current object\n");
    return false;
  }
  cs += 11;
  int ce = body.indexOf('}', cs);
  if (ce < 0) {
    WLOG("weather: no current end\n");
    return false;
  }

  float temp, feels, humidity, wind, windDir, codeFloat;
  if (!ExtractNumber(body, cs, ce, "\"temperature_2m\":", temp)) {
    WLOG("weather: missing temperature_2m\n");
    return false;
  }
  if (!ExtractNumber(body, cs, ce, "\"relative_humidity_2m\":", humidity)) humidity = 0;
  if (!ExtractNumber(body, cs, ce, "\"apparent_temperature\":", feels)) feels = temp;
  if (!ExtractNumber(body, cs, ce, "\"weather_code\":", codeFloat)) codeFloat = 3;
  if (!ExtractNumber(body, cs, ce, "\"wind_speed_10m\":", wind)) wind = 0;
  if (!ExtractNumber(body, cs, ce, "\"wind_direction_10m\":", windDir)) windDir = 0;

  float tmax = temp;
  float tmin = temp;
  int ds = body.indexOf("\"daily\":{");
  if (ds >= 0) {
    ds += 9;
    int de = body.indexOf('}', ds);
    if (de > ds) {
      ExtractNumber(body, ds, de, "\"temperature_2m_max\":[", tmax);
      ExtractNumber(body, ds, de, "\"temperature_2m_min\":[", tmin);
    }
  }

  weather.temp = temp;
  weather.feels = feels;
  weather.humidity = humidity;
  weather.wind = wind;
  weather.windDir = windDir;
  weather.tmin = tmin;
  weather.tmax = tmax;
  weather.code = (int)codeFloat;
  weather.valid = true;

  WLOG("weather: ok temp=%.1f hum=%.0f wind=%.1f min=%.0f max=%.0f code=%d\n",
       weather.temp, weather.humidity, weather.wind, weather.tmin, weather.tmax, weather.code);
  return true;
}

/* Drawing -------------------------------------------------------------------*/
static void RenderScreen()
{
  time_t now = time(nullptr);
  bool timeOk = now > 1600000000UL;
  struct tm tm;
  localtime_r(&now, &tm);

  char yearBuf[8];
  char dateBuf[32];
  char timeBuf[8];
  char tempBuf[16];
  char rangeBuf[24];
  char humBuf[24];
  char windBuf[32];

  if (timeOk) {
    snprintf(yearBuf, sizeof(yearBuf), "%d", tm.tm_year + 1900);
    snprintf(dateBuf, sizeof(dateBuf), "%d月%02d日 周%s", tm.tm_mon + 1, tm.tm_mday, WEEKDAYS[tm.tm_wday]);
    snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", tm.tm_hour, tm.tm_min);
  } else {
    strcpy(yearBuf, "----");
    strcpy(dateBuf, "----");
    strcpy(timeBuf, "--:--");
  }

  const char *weatherText;
  if (weather.valid) {
    snprintf(tempBuf, sizeof(tempBuf), "%.1f℃", weather.temp);
    snprintf(rangeBuf, sizeof(rangeBuf), "%.0f~%.0f℃", weather.tmin, weather.tmax);
    snprintf(humBuf, sizeof(humBuf), "湿度 %.0f%%", weather.humidity);
    snprintf(windBuf, sizeof(windBuf), "%s风 %.0fkm/h", WindDir(weather.windDir), weather.wind);
    weatherText = WeatherText(weather.code);
  } else {
    strcpy(tempBuf, "--℃");
    strcpy(rangeBuf, "--~--℃");
    strcpy(humBuf, "湿度 --%");
    strcpy(windBuf, "风 --");
    weatherText = "无数据";
  }

  Paint_SelectImage(BlackImage);
  Paint_Clear(WHITE);

  Paint_DrawLine(152, 4, 152, 122, BLACK, DOT_PIXEL_1X1, LINE_STYLE_SOLID);

  DrawStringCN(8, 2, "上海", &WeatherFont24, BLACK, WHITE);
  DrawStringCN(64, 8, yearBuf, &WeatherFont18, BLACK, WHITE);
  DrawStringCN(8, 28, dateBuf, &WeatherFont18, BLACK, WHITE);
  DrawClockString(8, 50, timeBuf);

  DrawWeatherIcon(166, 4, weather.valid ? weather.code : 3);
  DrawStringCN(238, 6, weatherText, &WeatherFont18, BLACK, WHITE);
  DrawStringCN(184, 42, tempBuf, &WeatherFont24, BLACK, WHITE);
  DrawStringCN(168, 68, rangeBuf, &WeatherFont18, BLACK, WHITE);
  DrawStringCN(168, 86, humBuf, &WeatherFont18, BLACK, WHITE);
  DrawStringCN(160, 104, windBuf, &WeatherFont18, BLACK, WHITE);
}

static void RefreshDisplay(bool full)
{
  EPD_2IN9_Init(full ? EPD_2IN9_FULL : EPD_2IN9_PART);
  EPD_2IN9_Display(BlackImage);
  EPD_2IN9_Sleep();
  delay(100); // 刷新后稍作稳定，避免电源纹波影响后续射频
}

/* Entry point ----------------------------------------------------------------*/
void setup()
{
  Serial.begin(115200);
  printf("\r\nWeather e-Paper Boot\r\n");
  DEV_Module_Init();

  UWORD Imagesize = ((EPD_2IN9_WIDTH % 8 == 0) ? (EPD_2IN9_WIDTH / 8) : (EPD_2IN9_WIDTH / 8 + 1)) * EPD_2IN9_HEIGHT;
  BlackImage = (UBYTE *)malloc(Imagesize);
  if (BlackImage == NULL) {
    printf("Failed to apply for black memory...\r\n");
    while (1);
  }

  Paint_NewImage(BlackImage, EPD_2IN9_WIDTH, EPD_2IN9_HEIGHT, 270, WHITE);
  Paint_SelectImage(BlackImage);
  Paint_Clear(WHITE);

  bool wifiOk = StartWiFi(false);
  bool weatherOk = false;

  if (wifiOk) {
    delay(1500);
    SyncTime(6000);
    WLOG("time: now=%lu\n", (unsigned long)time(nullptr));
    weatherOk = FetchWeather();
  }
  WLOG("setup: wifiOk=%d weatherOk=%d\n", wifiOk, weatherOk);

  RenderScreen();
  RefreshDisplay(true);

  if (wifiOk && !weatherOk) {
    weatherFailCount = 1;
    lastWeatherFetchMs = millis() - WEATHER_INTERVAL_MS + WEATHER_FAST_RETRY_MS;
  } else {
    weatherFailCount = 0;
    lastWeatherFetchMs = millis();
  }

  time_t t = time(nullptr);
  if (t > 1600000000UL) {
    struct tm tm;
    localtime_r(&t, &tm);
    lastRenderedMinute = tm.tm_min;
    lastFullRefreshMinute = tm.tm_min;
  }
}

/* Main loop -----------------------------------------------------------------*/
void loop()
{
  static bool wasConnected = false;
  static unsigned long disconnectedSinceMs = 0;
  static unsigned long lastHardWiFiResetMs = 0;
  static unsigned long lastTimeSync = 0;
  static bool forceUpdate = false;
  static bool forceWeatherFetch = false;

  unsigned long nowMs = millis();
  bool isConnected = (WiFi.status() == WL_CONNECTED);

  // 1. 不打断底层 AutoReconnect 的温和断线管理
  if (!isConnected) {
    if (wasConnected) {
      wasConnected = false;
      disconnectedSinceMs = nowMs;
      WLOG("wifi: lost connection (status=%d), waiting auto-reconnect...\n", WiFi.status());
    }
    if (disconnectedSinceMs == 0) {
      disconnectedSinceMs = nowMs;
    }
    // 只有底层自动重连超过 45 秒仍未成功时，才执行一次硬重置
    if (nowMs - disconnectedSinceMs >= WIFI_HARD_RETRY_MS &&
        nowMs - lastHardWiFiResetMs >= WIFI_HARD_RETRY_MS) {
      lastHardWiFiResetMs = nowMs;
      StartWiFi(true);
    }
  } else {
    // 刚刚恢复连接（无论是后台自动重连还是硬重置连上）
    if (!wasConnected) {
      wasConnected = true;
      disconnectedSinceMs = 0;
      WLOG("wifi: reconnected ip=%s\n", WiFi.localIP().toString().c_str());
      delay(2000); // 给手机热点 DHCP/NAT 2 秒稳定时间
      SyncTime(4000);
      weatherFailCount = 0;
      forceUpdate = true;
      forceWeatherFetch = true;
    } else if (time(nullptr) < 1600000000UL && nowMs - lastTimeSync >= 20000UL) {
      lastTimeSync = nowMs;
      SyncTime(3000);
      if (time(nullptr) > 1600000000UL) {
        forceUpdate = true;
      }
    }
  }

  // 2. 先拉取天气数据（避免墨水屏刷新升压时占用电源）
  if (WiFi.status() == WL_CONNECTED &&
      (forceWeatherFetch || nowMs - lastWeatherFetchMs >= WEATHER_INTERVAL_MS)) {
    forceWeatherFetch = false;
    WLOG("weather: fetch attempt (failures=%u)\n", weatherFailCount);
    if (FetchWeather()) {
      weatherFailCount = 0;
      lastWeatherFetchMs = nowMs;
      forceUpdate = true;
    } else {
      if (weatherFailCount < 255) {
        weatherFailCount++;
      }
      unsigned long retryMs = (weatherFailCount <= 10) ? WEATHER_FAST_RETRY_MS : WEATHER_RETRY_MS;
      WLOG("weather: retry in %lus\n", retryMs / 1000UL);
      lastWeatherFetchMs = nowMs - WEATHER_INTERVAL_MS + retryMs;
    }
  }

  // 3. 后执行墨水屏刷新
  time_t now = time(nullptr);
  if (now > 1600000000UL) {
    struct tm tm;
    localtime_r(&now, &tm);
    if (tm.tm_min != lastRenderedMinute || forceUpdate) {
      lastRenderedMinute = tm.tm_min;
      RenderScreen();
      if (tm.tm_min % FULL_REFRESH_MINUTE == 0 && tm.tm_min != lastFullRefreshMinute) {
        RefreshDisplay(true);
        lastFullRefreshMinute = tm.tm_min;
      } else {
        RefreshDisplay(false);
      }
      forceUpdate = false;
    }
  } else if (forceUpdate) {
    RenderScreen();
    RefreshDisplay(true);
    forceUpdate = false;
  }

  delay(200);
}