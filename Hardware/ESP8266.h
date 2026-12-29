#ifndef __ESP8266_H
#define __ESP8266_H

#include <stdint.h>
#define WIFI_SSID          "YOUR_WIFI_SSID"
#define WIFI_PASSWORD      "YOUR_WIFI_PASSWORD"

#define ONENET_PRODUCT_ID  "YOUR_ONENET_PRODUCT_ID"
#define ONENET_CLIENT_ID   "YOUR_DEVICE_NAME"
#define ONENET_USERNAME    "YOUR_ONENET_PRODUCT_ID"
#define ONENET_PASSWORD    "YOUR_ONENET_TOKEN"

#define ONENET_MQTT_HOST   "YOUR_ONENET_PRODUCT_ID.mqtts.acc.cmcconenet.cn"
#define ONENET_MQTT_PORT   1883

/* Node-RED 用的本地/公共 MQTT（EMQX） */
#define LOCAL_MQTT_HOST    "broker.emqx.io"
#define LOCAL_MQTT_PORT    1883
#define LOCAL_CLIENT_ID    "lihaibo_smoke"
#define LOCAL_TOPIC_SENSOR "lihaibo/sensor"
#define LOCAL_TOPIC_CMD    "lihaibo/cmd"

void ESP8266_Init(void);
void ESP8266_SendRaw(const char *cmd);
const char *ESP8266_GetRx(void);
uint8_t ESP8266_ConnectWiFi(const char *ssid, const char *pwd);
uint8_t ESP8266_ConnectMQTT(const char *client_id, const char *username, const char *password);
uint8_t ESP8266_ConnectLocal(void);
uint8_t ESP8266_PublishSmoke(uint16_t ppm);
uint8_t ESP8266_PublishLocal(uint16_t ppm, const char *status, uint16_t th);
uint8_t ESP8266_PollCommand(char *out, uint16_t out_size);

#endif
