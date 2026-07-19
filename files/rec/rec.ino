/*
 * ============================================================
 *  基于Zigbee协议的车辆间紧急避让通信系统 - 接收端
 *  硬件平台: ESP32-C6
 *  显示模块: 1.3寸 SH1106 OLED (I2C)
 *  警报模块: 无源蜂鸣器模块 (三引脚, PWM驱动)
 *  备选模块: DFPlayer Mini TTS 语音播报
 * ============================================================
 */

#include <esp_now.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110X.h>

// ======================== 如需启用 TTS 语音模块, 取消下方注释 ========================
// #define ENABLE_TTS
// ======================== ↑↑↑ TTS 开关 ↑↑↑ ========================

#ifdef ENABLE_TTS
#include <DFRobotDFPlayerMini.h>
#include <HardwareSerial.h>
HardwareSerial dfSerial(1);  // UART1
DFRobotDFPlayerMini dfPlayer;
#endif

// ======================== Zigbee 协议抽象层 ========================
#define zigbee_init              esp_now_init
#define zigbee_register_recv_cb  esp_now_register_recv_cb
#define ZIGBEE_OK                ESP_OK

// ======================== 引脚定义 ========================
#define OLED_SDA    18
#define OLED_SCL    19
#define BUZZER_PIN  2    // 无源蜂鸣器信号脚 (S)
#define LED_RX      23   // 接收状态 LED

// TTS 模块引脚 (备选)
#define DFP_RX      20   // DFPlayer TX -> ESP32 GPIO20 (RX)
#define DFP_TX      21   // DFPlayer RX -> ESP32 GPIO21 (TX)

// ======================== OLED 配置 ========================
#define SCREEN_WIDTH    128
#define SCREEN_HEIGHT   64
#define OLED_ADDR       0x3C
Adafruit_SH1106G display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// ======================== 消息数据帧 (与发送端一致) ========================
typedef struct zigbee_message {
  uint8_t  msgType;
  char     msgCode[5];
  char     textData[180];
  uint32_t timestamp;
  uint8_t  checksum;
} zigbee_message;

zigbee_message rxData;

// ======================== 蜂鸣器模式定义 ========================
enum BuzzerPattern {
  BUZZ_NONE = 0,
  BUZZ_RAPID,       // 0x01 紧急避让: 急促连续短响
  BUZZ_INTERVAL,    // 0x02 车辆故障: 中速间歇响
  BUZZ_SINGLE,      // 0x03 请求超车: 单次短响
  BUZZ_LONG         // 0x04 前方事故: 长鸣
};

// 蜂鸣器状态机
BuzzerPattern currentPattern = BUZZ_NONE;
unsigned long buzzerTimer = 0;
unsigned long buzzerStart = 0;
bool buzzerState = false;
int buzzerCycles = 0;

// LED 闪烁管理
unsigned long ledOffTime = 0;

// 消息计数与待机管理
uint32_t msgCount = 0;
unsigned long lastMsgTime = 0;
bool showingMessage = false;

// ======================== 校验和验证 ========================
uint8_t calcChecksum(zigbee_message* msg) {
  uint8_t sum = msg->msgType;
  for (int i = 0; i < 4; i++) sum += msg->msgCode[i];
  for (int i = 0; i < strlen(msg->textData); i++) sum += msg->textData[i];
  sum += (msg->timestamp & 0xFF);
  sum += ((msg->timestamp >> 8) & 0xFF);
  return sum;
}

// ======================== 获取消息类型标题 ========================
const char* getMsgTitle(uint8_t type) {
  switch (type) {
    case 0x01: return "!! EMERGENCY !!";
    case 0x02: return "* BREAKDOWN *";
    case 0x03: return "OVERTAKE REQ";
    case 0x04: return "!! ACCIDENT !!";
    case 0xFF: return "CUSTOM MSG";
    default:   return "UNKNOWN";
  }
}

// ======================== OLED 显示消息 ========================
void displayMessage(zigbee_message* msg) {
  display.clearDisplay();

  // 强制把textData截断到实际字符串长度，后面的字节全部清零
  int len = strlen(msg->textData);
  if (len < sizeof(msg->textData)) {
    memset(msg->textData + len, 0, sizeof(msg->textData) - len);
  }

  // 第一行: 消息类型标题
  display.setTextSize(1);
  display.setTextColor(SH110X_WHITE);

  const char* title = getMsgTitle(msg->msgType);
  int titleWidth = strlen(title) * 6;
  int titleX = (SCREEN_WIDTH - titleWidth) / 2;
  if (titleX < 0) titleX = 0;
  display.setCursor(titleX, 0);
  display.println(title);

  // 分隔线
  display.drawLine(0, 10, 127, 10, SH110X_WHITE);

  // 第二~四行: 消息文本
  display.setCursor(0, 14);
  display.setTextSize(1);

  char displayText[64];
  strncpy(displayText, msg->textData, 63);
  displayText[63] = '\0';
  display.println(displayText);

  // 底部: 消息序号 + 短代码
  display.drawLine(0, 53, 127, 53, SH110X_WHITE);
  display.setCursor(0, 56);
  display.printf("#%lu  [%s]", msgCount, msg->msgCode);

  display.setCursor(90, 56);
  display.printf("%lus", msg->timestamp / 1000);

  display.display();
}

// 显示待机画面 (大字 Zigbee)
void displayIdle() {
  display.clearDisplay();
  display.setTextSize(3);
  display.setTextColor(SH110X_WHITE);
  int textWidth = 6 * 3 * 6;  // 6字符 × 6px × size3 = 108px
  display.setCursor((SCREEN_WIDTH - textWidth) / 2, 20);
  display.println("Zigbee");
  display.display();
  showingMessage = false;
}

// ======================== 蜂鸣器控制 (非阻塞, PWM驱动) ========================
void startBuzzer(uint8_t msgType) {
  switch (msgType) {
    case 0x01:  // 紧急避让: 急促连续短响
      currentPattern = BUZZ_RAPID;
      buzzerCycles = 10;
      break;
    case 0x02:  // 车辆故障: 中速间歇响
      currentPattern = BUZZ_INTERVAL;
      buzzerCycles = 4;
      break;
    case 0x03:  // 请求超车: 单次短响
      currentPattern = BUZZ_SINGLE;
      buzzerCycles = 1;
      break;
    case 0x04:  // 前方事故: 长鸣
      currentPattern = BUZZ_LONG;
      buzzerCycles = 1;
      break;
    default:    // 自定义消息: 双响
      currentPattern = BUZZ_INTERVAL;
      buzzerCycles = 2;
      break;
  }
  buzzerTimer = millis();
  buzzerStart = millis();
  buzzerState = true;
  tone(BUZZER_PIN, 2700);
}

void updateBuzzer() {
  if (currentPattern == BUZZ_NONE) return;
  unsigned long now = millis();

  switch (currentPattern) {
    case BUZZ_RAPID:  // 50ms 响 / 50ms 停
      if (now - buzzerTimer >= 50) {
        buzzerTimer = now;
        buzzerState = !buzzerState;
        if (buzzerState) tone(BUZZER_PIN, 2700);
        else noTone(BUZZER_PIN);
        if (!buzzerState) buzzerCycles--;
        if (buzzerCycles <= 0) {
          noTone(BUZZER_PIN);
          currentPattern = BUZZ_NONE;
        }
      }
      break;

    case BUZZ_INTERVAL:  // 200ms 响 / 300ms 停
      if (buzzerState && (now - buzzerTimer >= 200)) {
        buzzerState = false;
        noTone(BUZZER_PIN);
        buzzerTimer = now;
      } else if (!buzzerState && (now - buzzerTimer >= 300)) {
        buzzerCycles--;
        if (buzzerCycles <= 0) {
          currentPattern = BUZZ_NONE;
        } else {
          buzzerState = true;
          tone(BUZZER_PIN, 2700);
          buzzerTimer = now;
        }
      }
      break;

    case BUZZ_SINGLE:  // 响 200ms 后停
      if (now - buzzerStart >= 200) {
        noTone(BUZZER_PIN);
        currentPattern = BUZZ_NONE;
      }
      break;

    case BUZZ_LONG:  // 响 2000ms 后停
      if (now - buzzerStart >= 2000) {
        noTone(BUZZER_PIN);
        currentPattern = BUZZ_NONE;
      }
      break;

    default:
      break;
  }
}

// ======================== TTS 播报 (备选) ========================
#ifdef ENABLE_TTS
void playTTS(uint8_t msgType) {
  uint8_t track = (msgType >= 0x01 && msgType <= 0x04) ? msgType : 5;
  dfPlayer.play(track);
  Serial.printf("[TTS] Playing track %d\n", track);
}
#endif

// ======================== 数据接收回调 ========================
void OnDataRecv(const esp_now_recv_info_t* info, const uint8_t* incomingData, int len) {
  if (len != sizeof(zigbee_message)) {
    Serial.printf("[WARN] Frame size mismatch: got %d, expected %d\n", len, sizeof(zigbee_message));
    return;
  }

  memcpy(&rxData, incomingData, sizeof(rxData));

  uint8_t expectedSum = calcChecksum(&rxData);
  if (rxData.checksum != expectedSum) {
    Serial.printf("[WARN] Checksum fail: got 0x%02X, expected 0x%02X\n", rxData.checksum, expectedSum);
  }

  msgCount++;

  // 串口日志
  Serial.println("\n========== Zigbee RX ==========");
  Serial.printf("  Type : 0x%02X (%s)\n", rxData.msgType, getMsgTitle(rxData.msgType));
  Serial.printf("  Code : %s\n", rxData.msgCode);
  Serial.printf("  Text : %s\n", rxData.textData);
  Serial.printf("  Time : %lu ms\n", rxData.timestamp);
  Serial.printf("  Sum  : 0x%02X\n", rxData.checksum);
  Serial.printf("  Count: %lu\n", msgCount);
  Serial.println("================================");

  Serial.printf("  From : %02X:%02X:%02X:%02X:%02X:%02X\n",
                info->src_addr[0], info->src_addr[1], info->src_addr[2],
                info->src_addr[3], info->src_addr[4], info->src_addr[5]);

  // OLED 显示
  displayMessage(&rxData);
  lastMsgTime = millis();
  showingMessage = true;

  // LED 闪烁
  digitalWrite(LED_RX, HIGH);
  ledOffTime = millis() + 500;

  // 蜂鸣器警报
  startBuzzer(rxData.msgType);

#ifdef ENABLE_TTS
  playTTS(rxData.msgType);
#endif
}

// ======================== Setup ========================
void setup() {
  Serial.begin(115200);

  // 引脚初始化
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LED_RX, OUTPUT);
  digitalWrite(LED_RX, LOW);

  // I2C + OLED 初始化
  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(OLED_ADDR, true)) {
    Serial.println("[FATAL] OLED init failed!");
  }
  display.clearDisplay();
  display.display();

#ifdef ENABLE_TTS
  dfSerial.begin(9600, SERIAL_8N1, DFP_RX, DFP_TX);
  if (!dfPlayer.begin(dfSerial)) {
    Serial.println("[WARN] DFPlayer init failed!");
  } else {
    dfPlayer.volume(25);
    Serial.println("[INFO] DFPlayer ready, volume=25");
  }
#endif

  // 开启射频
  WiFi.mode(WIFI_STA);
  esp_wifi_set_max_tx_power(34);  // 降低发射功率, 减少发热

  Serial.printf("\n[INFO] Receiver MAC: %s\n", WiFi.macAddress().c_str());

  // 初始化 Zigbee 协议栈
  if (zigbee_init() != ZIGBEE_OK) {
    Serial.println("[FATAL] Zigbee init failed!");
    return;
  }

  // 注册接收回调
  zigbee_register_recv_cb(OnDataRecv);

  // 关闭板载 RGB LED 并显示待机画面
  neopixelWrite(8, 0, 0, 0);
  displayIdle();

  Serial.println("\n====================================");
  Serial.println("  Zigbee V2V Receiver Ready");
  Serial.println("  Waiting for incoming messages...");
#ifdef ENABLE_TTS
  Serial.println("  TTS module: ENABLED");
#else
  Serial.println("  TTS module: DISABLED");
#endif
  Serial.println("====================================\n");
}

// ======================== Loop ========================
void loop() {
  // 非阻塞蜂鸣器状态机
  updateBuzzer();

  // LED 自动关闭
  if (ledOffTime > 0 && millis() > ledOffTime) {
    digitalWrite(LED_RX, LOW);
    ledOffTime = 0;
  }

  // 10秒无新消息，切换回待机画面
  if (showingMessage && (millis() - lastMsgTime >= 10000)) {
    displayIdle();
  }

  // 持续压灭板载 RGB LED
  neopixelWrite(8, 0, 0, 0);
}
