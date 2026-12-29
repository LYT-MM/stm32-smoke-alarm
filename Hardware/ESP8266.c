#include "stm32f10x.h"
#include <stdio.h>
#include <string.h>
#include "Delay.h"
#include "ESP8266.h"

/* USART1: PA9(TX) -> ESP8266 RX，PA10(RX) <- ESP8266 TX */
static char RxBuf[512];
static volatile uint16_t RxLen = 0;

/* 初始化 USART1：PA9(TX)/PA10(RX)，115200 8N1，开启接收中断 */
void ESP8266_Init(void)
{
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_USART1, ENABLE);

	GPIO_InitTypeDef GPIO_InitStructure;
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_9;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(GPIOA, &GPIO_InitStructure);

	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_10;
	GPIO_Init(GPIOA, &GPIO_InitStructure);

	USART_InitTypeDef USART_InitStructure;
	USART_InitStructure.USART_BaudRate = 115200;
	USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
	USART_InitStructure.USART_Mode = USART_Mode_Tx | USART_Mode_Rx;
	USART_InitStructure.USART_Parity = USART_Parity_No;
	USART_InitStructure.USART_StopBits = USART_StopBits_1;
	USART_InitStructure.USART_WordLength = USART_WordLength_8b;
	USART_Init(USART1, &USART_InitStructure);

	USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);

	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
	NVIC_InitTypeDef NVIC_InitStructure;
	NVIC_InitStructure.NVIC_IRQChannel = USART1_IRQn;
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2;
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
	NVIC_Init(&NVIC_InitStructure);

	USART_Cmd(USART1, ENABLE);
}

/* 串口接收中断：把收到的每个字节追加到 RxBuf，供解析使用 */
void USART1_IRQHandler(void)
{
	if (USART_GetITStatus(USART1, USART_IT_RXNE) != RESET)
	{
		char c = (char)USART_ReceiveData(USART1);
		if (RxLen < sizeof(RxBuf) - 1)
		{
			RxBuf[RxLen++] = c;
			RxBuf[RxLen] = '\0';
		}
	}
}

/* 向 ESP8266 发送字符串（逐字节等待发送寄存器空） */
static void ESP8266_SendString(const char *s)
{
	while (*s)
	{
		USART_SendData(USART1, (uint8_t)*s++);
		while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET);
	}
}

/* 发送原始字节（用于 MQTT 二进制报文，不能当字符串处理） */
static void ESP8266_SendBytes(const uint8_t *data, uint16_t len)
{
	uint16_t i;
	for (i = 0; i < len; i++)
	{
		USART_SendData(USART1, data[i]);
		while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET);
	}
}

/* 清空接收缓冲区，准备接收新的回复 */
static void ESP8266_ClearRx(void)
{
	RxLen = 0;
	RxBuf[0] = '\0';
}

/* 在接收缓冲中等待指定字符串出现，超时返回 0 */
static uint8_t ESP8266_WaitFor(const char *expect, uint16_t timeout_ms)
{
	uint16_t i;
	for (i = 0; i < timeout_ms; i++)
	{
		if (strstr(RxBuf, expect) != NULL)
			return 1;
		Delay_ms(1);
	}
	return 0;
}

/* 发送 AT 指令（自动补 \r\n）并等待期望回复 */
static uint8_t ESP8266_SendAT(const char *cmd, const char *expect, uint16_t timeout_ms)
{
	ESP8266_ClearRx();
	ESP8266_SendString(cmd);
	ESP8266_SendString("\r\n");
	return ESP8266_WaitFor(expect, timeout_ms);
}

/* 发送裸字符串并清空接收缓冲（AT 自检模式用） */
void ESP8266_SendRaw(const char *cmd)
{
	ESP8266_ClearRx();
	ESP8266_SendString(cmd);
}

/* 返回接收缓冲区指针（AT 自检模式用） */
const char *ESP8266_GetRx(void)
{
	return RxBuf;
}

/* ---------- MQTT 报文组包 ---------- */

/* 编码 MQTT 剩余长度字段（可变长整数），返回占用字节数 */
static uint8_t mqtt_encode_len(uint8_t *p, uint16_t n)
{
	uint8_t i = 0;
	do
	{
		uint8_t b = n % 128;
		n /= 128;
		if (n > 0) b |= 0x80;
		p[i++] = b;
	} while (n > 0);
	return i;
}

/* 组 CONNECT 报文：with_auth=1 时携带用户名/密码（OneNET），0 时匿名（EMQX） */
static uint16_t mqtt_build_connect(uint8_t *out, const char *cid, const char *user, const char *pwd, uint8_t with_auth)
{
	uint8_t body[400];
	uint16_t n = 0;
	uint16_t l;
	uint8_t hlen;

	body[n++] = 0x00; body[n++] = 0x04;
	body[n++] = 'M'; body[n++] = 'Q'; body[n++] = 'T'; body[n++] = 'T';
	body[n++] = 0x04;		/* MQTT 3.1.1 */
	body[n++] = with_auth ? 0xC2 : 0x02;	/* CleanSession (+ Username/Password) */
	body[n++] = 0x00; body[n++] = 60;

	l = strlen(cid);
	body[n++] = l >> 8; body[n++] = l & 0xFF;
	memcpy(&body[n], cid, l); n += l;

	if (with_auth)
	{
		l = strlen(user);
		body[n++] = l >> 8; body[n++] = l & 0xFF;
		memcpy(&body[n], user, l); n += l;

		l = strlen(pwd);
		body[n++] = l >> 8; body[n++] = l & 0xFF;
		memcpy(&body[n], pwd, l); n += l;
	}

	out[0] = 0x10;
	hlen = mqtt_encode_len(&out[1], n);
	memcpy(&out[1 + hlen], body, n);
	return 1 + hlen + n;
}

/* 组 PUBLISH 报文（QoS 0）：固定头 + 主题 + 负载 */
static uint16_t mqtt_build_publish(uint8_t *out, const char *topic, const char *payload)
{
	uint16_t tlen = strlen(topic);
	uint16_t plen = strlen(payload);
	uint16_t n = 2 + tlen + plen;
	uint8_t hlen;

	out[0] = 0x30;			/* PUBLISH, QoS 0 */
	hlen = mqtt_encode_len(&out[1], n);
	out[1 + hlen] = tlen >> 8;
	out[2 + hlen] = tlen & 0xFF;
	memcpy(&out[3 + hlen], topic, tlen);
	memcpy(&out[3 + hlen + tlen], payload, plen);
	return 1 + hlen + n;
}

/* 组 SUBSCRIBE 报文（QoS 0）：主题过滤器 + 期望 QoS */
static uint16_t mqtt_build_subscribe(uint8_t *out, uint16_t pid, const char *topic)
{
	uint16_t tlen = strlen(topic);
	uint16_t n = 2 + 2 + tlen + 1;
	uint8_t hlen;

	out[0] = 0x82;			/* SUBSCRIBE, QoS 0 */
	hlen = mqtt_encode_len(&out[1], n);
	out[1 + hlen] = pid >> 8;
	out[2 + hlen] = pid & 0xFF;
	out[3 + hlen] = tlen >> 8;
	out[4 + hlen] = tlen & 0xFF;
	memcpy(&out[5 + hlen], topic, tlen);
	out[5 + hlen + tlen] = 0x00;
	return 1 + hlen + n;
}

/* 通过 AT+CIPSEND 把报文发到指定链路（0=OneNET，1=EMQX），可等待指定确认 */
static uint8_t ESP8266_TcpSend(uint8_t link, const uint8_t *data, uint16_t len, const char *wait_str, uint16_t timeout_ms)
{
	char cmd[32];

	ESP8266_ClearRx();
	sprintf(cmd, "AT+CIPSEND=%u,%u", (unsigned int)link, (unsigned int)len);
	ESP8266_SendString(cmd);
	ESP8266_SendString("\r\n");
	if (!ESP8266_WaitFor(">", 2000))
		return 0;

	ESP8266_SendBytes(data, len);

	if (wait_str == 0)
		return 1;
	return ESP8266_WaitFor(wait_str, timeout_ms);
}

/* ---------- 对外接口 ---------- */

/* 连接 WiFi：测试模块 → Station 模式 → 连热点 → 开启多连接模式 */
uint8_t ESP8266_ConnectWiFi(const char *ssid, const char *pwd)
{
	char cmd[128];

	ESP8266_SendAT("AT", "OK", 1500);
	ESP8266_SendAT("AT+CWMODE=1", "OK", 1500);

	sprintf(cmd, "AT+CWJAP=\"%s\",\"%s\"", ssid, pwd);
	if (!ESP8266_SendAT(cmd, "OK", 20000))
		return 0;

	ESP8266_SendAT("AT+CIPMUX=1", "OK", 1000);
	return 1;
}

/* 连接 OneNET：TCP 链路0 → 发 CONNECT（带 token）→ 等服务器回 CONNACK */
uint8_t ESP8266_ConnectMQTT(const char *client_id, const char *username, const char *password)
{
	char cmd[96];
	uint8_t pkt[420];
	uint16_t len;

	ESP8266_SendAT("AT+CIPCLOSE=0", "OK", 1000);	/* 清理旧连接，失败无妨 */

	sprintf(cmd, "AT+CIPSTART=0,\"TCP\",\"%s\",%d", ONENET_MQTT_HOST, ONENET_MQTT_PORT);
	if (!ESP8266_SendAT(cmd, "OK", 6000))
		return 0;

	len = mqtt_build_connect(pkt, client_id, username, password, 1);
	if (!ESP8266_TcpSend(0, pkt, len, 0, 0))
		return 0;

	/* 服务器返回 CONNACK 时会出现 +IPD */
	return ESP8266_WaitFor("+IPD,", 5000);
}

/* 连接 EMQX：TCP 链路1 → 匿名 CONNECT → 订阅命令主题 lihaibo/cmd */
uint8_t ESP8266_ConnectLocal(void)
{
	char cmd[96];
	uint8_t pkt[128];
	uint16_t len;

	ESP8266_SendAT("AT+CIPCLOSE=1", "OK", 1000);

	sprintf(cmd, "AT+CIPSTART=1,\"TCP\",\"%s\",%d", LOCAL_MQTT_HOST, LOCAL_MQTT_PORT);
	if (!ESP8266_SendAT(cmd, "OK", 6000))
		return 0;

	len = mqtt_build_connect(pkt, LOCAL_CLIENT_ID, "", "", 0);
	if (!ESP8266_TcpSend(1, pkt, len, 0, 0))
		return 0;

	if (!ESP8266_WaitFor("+IPD,", 5000))
		return 0;

	/* 订阅命令主题，用于网页下发阈值 */
	len = mqtt_build_subscribe(pkt, 2, LOCAL_TOPIC_CMD);
	ESP8266_TcpSend(1, pkt, len, "SEND OK", 3000);
	return 1;
}

/* 向 OneNET 上报数据点：主题 $sys/{产品ID}/{设备名}/dp/post/json */
uint8_t ESP8266_PublishSmoke(uint16_t ppm)
{
	char topic[96];
	char payload[64];
	uint8_t pkt[200];
	uint16_t len;

	sprintf(topic, "$sys/%s/%s/dp/post/json", ONENET_PRODUCT_ID, ONENET_CLIENT_ID);
	sprintf(payload, "{\"id\":123,\"dp\":{\"smoke\":[{\"v\":%u}]}}", (unsigned int)ppm);

	len = mqtt_build_publish(pkt, topic, payload);
	return ESP8266_TcpSend(0, pkt, len, "SEND OK", 1500);
}

/* 向 EMQX 发布传感器数据（网页/小程序/智能体订阅此主题） */
uint8_t ESP8266_PublishLocal(uint16_t ppm, const char *status, uint16_t th)
{
	char payload[96];
	uint8_t pkt[200];
	uint16_t len;

	sprintf(payload, "{\"smoke\":%u,\"status\":\"%s\",\"th\":%u}",
	        (unsigned int)ppm, status, (unsigned int)th);
	len = mqtt_build_publish(pkt, LOCAL_TOPIC_SENSOR, payload);
	return ESP8266_TcpSend(1, pkt, len, "SEND OK", 1500);
}

/* 在二进制缓冲区中查找子串，找到返回起始下标，否则返回 0xFFFF */
static uint16_t esp_find(const char *buf, uint16_t len, const char *seq)
{
	uint16_t sl = strlen(seq);
	uint16_t i;

	if (len < sl) return 0xFFFF;
	for (i = 0; i + sl <= len; i++)
	{
		if (memcmp(&buf[i], seq, sl) == 0)
			return i;
	}
	return 0xFFFF;
}

/* 从串口缓冲解析 EMQX 下发的 +IPD 帧，取出 MQTT PUBLISH 的 payload（JSON 命令） */
uint8_t ESP8266_PollCommand(char *out, uint16_t out_size)
{
	uint16_t pos = esp_find(RxBuf, RxLen, "+IPD,1,");
	uint16_t i, dlen = 0, dstart, end, remain;
	uint16_t tlen, pstart, plen;
	uint8_t *d;
	uint8_t ok = 0;

	if (pos == 0xFFFF)
		return 0;

	i = pos + 7;
	while (i < RxLen && RxBuf[i] >= '0' && RxBuf[i] <= '9')
	{
		dlen = dlen * 10 + (uint16_t)(RxBuf[i] - '0');
		i++;
	}
	if (i >= RxLen || RxBuf[i] != ':')
		return 0;
	dstart = i + 1;
	if ((uint32_t)dstart + dlen > RxLen)
		return 0;			/* 帧还没收完，下次再试 */

	d = (uint8_t *)&RxBuf[dstart];
	if (d[0] == 0x30 && dlen >= 5)
	{
		tlen = ((uint16_t)d[2] << 8) | d[3];
		pstart = 4 + tlen;
		if (pstart < dlen)
		{
			plen = dlen - pstart;
			if (plen >= out_size) plen = out_size - 1;
			memcpy(out, &d[pstart], plen);
			out[plen] = '\0';
			ok = 1;
		}
	}

	end = dstart + dlen;
	remain = RxLen - end;
	memmove(&RxBuf[pos], &RxBuf[end], remain);
	RxLen = pos + remain;
	RxBuf[RxLen] = '\0';

	return ok;
}
