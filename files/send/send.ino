/*
 * ============================================================
 *  基于Zigbee协议的车辆间紧急避让通信系统 - 发送端
 *  硬件平台: ESP32-C6
 *  按键模块: DFRobot 数字按键模块 × 4
 * ============================================================
 */

#include <esp_now.h>
#include <WiFi.h>
#include <esp_wifi.h>

// ======================== Zigbee 协议抽象层 ========================
#define zigbee_init              esp_now_init
#define zigbee_send              esp_now_send
#define zigbee_register_send_cb  esp_now_register_send_cb
#define zigbee_add_peer          esp_now_add_peer
#define zigbee_peer_info_t       esp_now_peer_info_t
#define zigbee_send_info_t       esp_now_send_info_t
#define zigbee_send_status_t     esp_now_send_status_t
#define ZIGBEE_SEND_SUCCESS      ESP_NOW_SEND_SUCCESS
#define ZIGBEE_OK                ESP_OK

// ======================== 引脚定义 ========================
// DFRobot 按键模块 (自带下拉电阻，按下输出 HIGH)
#define BTN_EMERGENCY   4    // BTN1: 紧急避让
#define BTN_BREAKDOWN   5    // BTN2: 车辆故障
#define BTN_OVERTAKE    6    // BTN3: 请求超车
#define BTN_ACCIDENT    7    // BTN4: 前方事故

// LED 状态指示灯
#define LED_SUCCESS     10   // 绿色 LED: 发送成功
#define LED_FAIL        11   // 红色 LED: 发送失败

// ======================== 目标节点 MAC 地址 ========================
// !! 请替换为你的接收端 ESP32-C6 的实际 MAC 地址 !!
uint8_t targetAddress[] = {0x54, 0x32, 0x04, 0x32, 0xC3, 0x20};

// ======================== 消息数据帧 ========================
typedef struct zigbee_message {
  uint8_t  msgType;        // 消息类型代码 (0x01~0x04)
  char     msgCode[5];     // 消息短代码
  char     textData[180];  // 消息文本内容
  uint32_t timestamp;      // 发送时间戳 (millis)
  uint8_t  checksum;       // 校验和
} zigbee_message;

zigbee_message myData;
zigbee_peer_info_t peerInfo;

// ======================== 消息预设表 ========================
struct PresetMessage {
  uint8_t     type;
  const char* code;
  const char* text;
};

const PresetMessage presets[] = {
  { 0x01, "EMRG", "EMERGENCY! Please yield immediately!" },
  { 0x02, "FAIL", "Vehicle breakdown ahead, please slow down" },
  { 0x03, "PASS", "Requesting overtake, please assist" },
  { 0x04, "ACDT", "Accident ahead, please detour" }
};

// ======================== 按钮状态管理 ========================
const uint8_t btnPins[] = { BTN_EMERGENCY, BTN_BREAKDOWN, BTN_OVERTAKE, BTN_ACCIDENT };
bool lastBtnState[] = { LOW, LOW, LOW, LOW };
bool confirmedState[] = { LOW, LOW, LOW, LOW };
unsigned long lastDebounceTime[] = { 0, 0, 0, 0 };
const unsigned long DEBOUNCE_DELAY = 50;

// ======================== LED 闪烁管理 ========================
unsigned long ledOffTime = 0;
uint8_t activeLedPin = 0;

// ======================== 校验和计算 ========================
uint8_t calcChecksum(zigbee_message* msg) {
  uint8_t sum = msg->msgType;
  for (int i = 0; i < 4; i++) sum += msg->msgCode[i];
  for (int i = 0; i < strlen(msg->textData); i++) sum += msg->textData[i];
  sum += (msg->timestamp & 0xFF);
  sum += ((msg->timestamp >> 8) & 0xFF);
  return sum;
}

// ======================== 构建并发送消息 ========================
void sendPresetMessage(uint8_t index) {
  if (index >= 4) return;

  memset(&myData, 0, sizeof(myData));

  myData.msgType = presets[index].type;
  strncpy(myData.msgCode, presets[index].code, sizeof(myData.msgCode) - 1);
  myData.msgCode[sizeof(myData.msgCode) - 1] = '\0';
  strncpy(myData.textData, presets[index].text, sizeof(myData.textData) - 1);
  myData.textData[sizeof(myData.textData) - 1] = '\0';
  myData.timestamp = millis();
  myData.checksum = calcChecksum(&myData);

  Serial.printf("\n[Zigbee TX] Type: 0x%02X | Code: %s\n", myData.msgType, myData.msgCode);
  Serial.printf("[Zigbee TX] Text: %s\n", myData.textData);

  esp_err_t result = zigbee_send(targetAddress, (uint8_t*)&myData, sizeof(myData));
  if (result != ZIGBEE_OK) {
    Serial.println("[ERROR] Zigbee link error");
    flashLED(LED_FAIL);
  }
}

// 串口自定义消息发送 (调试模式, msgType = 0xFF)
void sendSerialMessage(const char* text) {
  memset(&myData, 0, sizeof(myData));

  myData.msgType = 0xFF;
  strncpy(myData.msgCode, "CUST", sizeof(myData.msgCode) - 1);
  myData.msgCode[sizeof(myData.msgCode) - 1] = '\0';
  strncpy(myData.textData, text, sizeof(myData.textData) - 1);
  myData.textData[sizeof(myData.textData) - 1] = '\0';
  myData.timestamp = millis();
  myData.checksum = calcChecksum(&myData);

  Serial.printf("\n[Serial TX] Custom: %s\n", myData.textData);

  esp_err_t result = zigbee_send(targetAddress, (uint8_t*)&myData, sizeof(myData));
  if (result != ZIGBEE_OK) {
    Serial.println("[ERROR] Zigbee link error");
    flashLED(LED_FAIL);
  }
}

// ======================== LED 控制 ========================
void flashLED(uint8_t pin) {
  if (activeLedPin > 0) digitalWrite(activeLedPin, LOW);
  digitalWrite(pin, HIGH);
  activeLedPin = pin;
  ledOffTime = millis() + 300;
}

// ======================== 发送回调 ========================
void OnDataSent(const zigbee_send_info_t* info, zigbee_send_status_t status) {
  if (status == ZIGBEE_SEND_SUCCESS) {
    Serial.println("[Zigbee Status] -> Delivered OK");
    flashLED(LED_SUCCESS);
  } else {
    Serial.println("[Zigbee Status] -> Delivery FAILED");
    flashLED(LED_FAIL);
  }
}

// ======================== Setup ========================
void setup() {
  Serial.begin(115200);

  // 初始化按钮引脚 (DFRobot 模块自带下拉, 按下为 HIGH)
  for (int i = 0; i < 4; i++) {
    pinMode(btnPins[i], INPUT);
  }

  // 初始化 LED
  pinMode(LED_SUCCESS, OUTPUT);
  pinMode(LED_FAIL, OUTPUT);
  digitalWrite(LED_SUCCESS, LOW);
  digitalWrite(LED_FAIL, LOW);

  // 开启射频
  WiFi.mode(WIFI_STA);
  esp_wifi_set_max_tx_power(34);  // 降低发射功率, 减少发热
  WiFi.setSleep(true);            // 空闲时省电

  // 打印本机 MAC 地址 (用于配置接收端)
  Serial.printf("\n[INFO] Sender MAC: %s\n", WiFi.macAddress().c_str());

  // 初始化 Zigbee 协议栈
  if (zigbee_init() != ZIGBEE_OK) {
    Serial.println("[FATAL] Zigbee init failed!");
    return;
  }

  zigbee_register_send_cb(OnDataSent);

  // 配置并绑定目标节点
  memcpy(peerInfo.peer_addr, targetAddress, 6);
  peerInfo.channel = 0;
  peerInfo.encrypt = false;

  if (zigbee_add_peer(&peerInfo) != ZIGBEE_OK) {
    Serial.println("[FATAL] Peer binding failed!");
    return;
  }

  Serial.println("\n====================================");
  Serial.println("  Zigbee V2V Sender Ready");
  Serial.println("  BTN1=Emergency  BTN2=Breakdown");
  Serial.println("  BTN3=Overtake   BTN4=Accident");
  Serial.println("  Serial input = custom message");
  Serial.println("====================================\n");
}

// ======================== Loop ========================
void loop() {
  // --- 按钮扫描 (带消抖) ---
  for (int i = 0; i < 4; i++) {
    bool reading = digitalRead(btnPins[i]);

    if (reading != lastBtnState[i]) {
      lastDebounceTime[i] = millis();
    }

    if ((millis() - lastDebounceTime[i]) > DEBOUNCE_DELAY) {
      if (reading != confirmedState[i]) {
        confirmedState[i] = reading;
        if (reading == HIGH) {
          Serial.printf("[BTN] Button %d pressed\n", i + 1);
          sendPresetMessage(i);
        }
      }
    }

    lastBtnState[i] = reading;
  }

  // --- 串口文本输入 (调试模式) ---
  if (Serial.available() > 0) {
    String input = Serial.readStringUntil('\n');
    input.trim();
    if (input.length() > 0) {
      sendSerialMessage(input.c_str());
    }
  }

  // --- LED 自动关闭 ---
  if (activeLedPin > 0 && millis() > ledOffTime) {
    digitalWrite(activeLedPin, LOW);
    activeLedPin = 0;
  }
}
