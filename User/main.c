#include "stm32f10x.h"
#include "Delay.h"
#include "Buzzer.h"
#include "SmokeSensor.h"
#include "OLED.h"
#include "ESP8266.h"
#include "Fan.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#define SMOKE_THRESHOLD		100.0f	/* 报警阈值，单位 ppm */
#define SMOKE_HYSTERESIS	20.0f	/* 回落 20ppm 才解除报警，防止临界抖动 */

#define AT_TEST			0	/* 1 = 串口自检模式，测完改回 0 */
#define FAN_TEST		0	/* 1 = 风扇闪烁测试，测完改回 0 */

#if AT_TEST
/* 在 OLED 指定行显示串口回复的前 16 个可打印字符（自检用） */
static void Show16(uint8_t Line, const char *s)
{
	char buf[17];
	uint8_t i = 0;

	while (*s == '\r' || *s == '\n') s++;
	while (i < 16 && s[i] && s[i] != '\r' && s[i] != '\n')
	{
		buf[i] = s[i];
		i++;
	}
	buf[i] = '\0';

	OLED_ShowString(Line, 1, "                ");
	OLED_ShowString(Line, 1, buf);
}

/* 串口自检：循环发送 AT / AT+GMR / AT+MQTTUSERCFG=?，结果显示在 OLED */
static void AT_Test(void)
{
	const char *rx;

	OLED_Init();
	ESP8266_Init();
	OLED_Clear();
	OLED_ShowString(1, 1, "AT TEST");

	while(1)
	{
		ESP8266_SendRaw("AT\r\n");
		Delay_ms(800);
		Show16(2, ESP8266_GetRx());

		ESP8266_SendRaw("AT+GMR\r\n");
		Delay_ms(1500);
		Show16(3, ESP8266_GetRx());

		ESP8266_SendRaw("AT+MQTTUSERCFG=?\r\n");
		Delay_ms(1500);
		rx = ESP8266_GetRx();
		OLED_ShowString(4, 1, "                ");
		OLED_ShowString(4, 1, strstr(rx, "ERROR") ? "NO MQTT CMD" : "MQTT OK");

		Delay_ms(2000);
	}
}
#endif

/* 解析命令 {"cmd":"th","value":数值}
 * 解析成功返回 1 并写入 *out；不是阈值命令或数值越界返回 0 */
static uint8_t parse_threshold(const char *s, float *out)
{
	const char *p = strstr(s, "\"th\"");
	const char *v;
	int n;

	if (!p) return 0;
	v = strstr(p, "\"value\"");
	if (!v) return 0;
	v = strchr(v, ':');
	if (!v) return 0;

	n = atoi(v + 1);
	if (n < 1 || n > 9999) return 0;

	*out = (float)n;
	return 1;
}

/* 在 OLED 第 1 行显示两路连接状态：C=OneNET，L=EMQX */
static void ShowLink(uint8_t cloud, uint8_t local)
{
	char st[17];
	sprintf(st, "SMOKE  C%u L%u", (unsigned int)cloud, (unsigned int)local);
	OLED_ShowString(1, 1, st);
}

/* 主函数：初始化外设 → 预热标定 → 连接 OneNET/EMQX → 循环采集、报警、上报、处理命令 */
int main(void)
{
#if AT_TEST
	AT_Test();
#endif
	float ppm;
	float ppm_f = 0.0f;		/* 平滑后的浓度 */
	float threshold = SMOKE_THRESHOLD;
	char cmd_buf[96];
	uint16_t show;
	uint8_t alarm = 0;
	uint8_t cloud_ok = 0;
	uint8_t local_ok = 0;
	uint8_t c_fail = 0;		/* OneNET 连续发送失败次数 */
	uint8_t l_fail = 0;		/* EMQX 连续发送失败次数 */
	uint8_t pub_cnt = 0;
	uint8_t retry_cnt = 0;
	uint8_t fan_mode = 0;	/* 0=自动，1=强制开，2=强制关 */

	OLED_Init();						/* 初始化 OLED 显示屏 */
	OLED_ShowString(1, 1, "SMOKE MONITOR");
	OLED_ShowString(4, 1, "WARMING...");

	Buzzer_Init();						/* 蜂鸣器：PB12 + TIM2 方波 */
	Fan_Init();							/* 风扇继电器：PB13 */
	SmokeSensor_Init();					/* 烟雾传感器：ADC1_IN1(PA1) */

#if FAN_TEST
	/* 风扇测试模式：每 1.5 秒开/关一次，用于验证继电器极性与接线 */
	OLED_ShowString(1, 1, "FAN TEST");
	while(1)
	{
		Fan_ON();
		OLED_ShowString(2, 1, "FAN ON  ");
		Delay_ms(1500);
		Fan_OFF();
		OLED_ShowString(2, 1, "FAN OFF ");
		Delay_ms(1500);
	}
#endif

	Delay_ms(60000);			/* MQ-2 预热：洁净空气中至少 1 分钟 */
	SmokeSensor_Calibrate();	/* 标定基准 R0：必须在洁净空气中执行 */

	OLED_Clear();
	OLED_ShowString(1, 1, "SMOKE MONITOR");
	OLED_ShowString(2, 1, "CONNECTING...");

	ESP8266_Init();						/* 初始化串口 USART1 */
	if (ESP8266_ConnectWiFi(WIFI_SSID, WIFI_PASSWORD))	/* 连 WiFi */
	{
		if (ESP8266_ConnectMQTT(ONENET_CLIENT_ID, ONENET_USERNAME, ONENET_PASSWORD))
			cloud_ok = 1;				/* OneNET 连接成功 */
		if (ESP8266_ConnectLocal())
			local_ok = 1;				/* EMQX 连接成功 */
	}

	ShowLink(cloud_ok, local_ok);

	while(1)
	{
		/* 读取浓度并做一阶低通平滑，抑制传感器跳动 */
		{
			float raw = SmokeSensor_GetPPM();
			if (ppm_f <= 0.0f)
				ppm_f = raw;
			else
				ppm_f = ppm_f * 0.8f + raw * 0.2f;
			ppm = ppm_f;
		}

		/* 处理云台下发的命令（阈值 / 风扇 / 标定） */
		if (ESP8266_PollCommand(cmd_buf, sizeof(cmd_buf)))
		{
			char tmp[17];
			uint8_t i;
			for (i = 0; i < 16 && cmd_buf[i]; i++) tmp[i] = cmd_buf[i];
			tmp[i] = '\0';
			OLED_ShowString(1, 1, "                ");
			OLED_ShowString(1, 1, tmp);

			if (strstr(cmd_buf, "\"cal\""))
			{
				SmokeSensor_Calibrate();
				OLED_ShowString(4, 1, "CALIBRATED      ");
			}
			else if (strstr(cmd_buf, "\"fan\""))
			{
				const char *v = strstr(cmd_buf, "\"value\"");
				if (v) v = strchr(v, ':');
				if (v)
				{
					if (strstr(v, "on")) fan_mode = 1;
					else if (strstr(v, "off")) fan_mode = 2;
					else fan_mode = 0;
					OLED_ShowString(4, 1, "FAN CMD         ");
				}
			}
			else if (parse_threshold(cmd_buf, &threshold))
				OLED_ShowString(4, 1, "TH UPDATED      ");
			Delay_ms(800);
			ShowLink(cloud_ok, local_ok);	/* 命令显示完恢复连接状态 */
		}

		/* 阈值判断：超过阈值报警，低于“阈值-迟滞”才解除，防止临界抖动 */
		if (ppm >= threshold)
			alarm = 1;
		else if (ppm < threshold - SMOKE_HYSTERESIS)
			alarm = 0;

		if (alarm)
		{
			Buzzer_ON();
		}
		else
		{
			Buzzer_OFF();
		}

		/* 风扇：优先执行云端强制指令，否则跟随报警状态自动控制 */
		if (fan_mode == 1)
			Fan_ON();
		else if (fan_mode == 2)
			Fan_OFF();
		else if (alarm)
			Fan_ON();
		else
			Fan_OFF();

		/* 刷新 OLED：浓度、当前阈值、报警状态 */
		show = (uint16_t)(ppm + 0.5f);

		OLED_ShowString(2, 1, "PPM:");
		OLED_ShowNum(2, 5, show, 4);
		OLED_ShowString(3, 1, "TH :");
		OLED_ShowNum(3, 5, (uint32_t)threshold, 4);
		OLED_ShowString(4, 1, alarm ? "ALARM! FAN ON   " : "NORMAL          ");

		/* 每约 2.5 秒向 OneNET 和 EMQX 各上报一次 */
		pub_cnt++;
		if (pub_cnt >= 13)			/* 约 2.5 秒上报一次 */
		{
			pub_cnt = 0;
			/* 连续 3 次发送失败才判定掉线，避免网络抖动导致状态闪烁 */
			if (cloud_ok)
			{
				if (ESP8266_PublishSmoke(show))
					c_fail = 0;
				else if (++c_fail >= 3)
				{
					c_fail = 0;
					cloud_ok = 0;
				}
			}
			if (local_ok)
			{
				if (ESP8266_PublishLocal(show, alarm ? "ALARM" : "NORMAL", (uint16_t)threshold))
					l_fail = 0;
				else if (++l_fail >= 3)
				{
					l_fail = 0;
					local_ok = 0;
				}
			}

			/* 任一路掉线：约 10 秒尝试重连一次 */
			if (!cloud_ok || !local_ok)
			{
				if (++retry_cnt >= 4)
				{
					retry_cnt = 0;
					if (ESP8266_ConnectWiFi(WIFI_SSID, WIFI_PASSWORD))
					{
						if (!cloud_ok &&
						    ESP8266_ConnectMQTT(ONENET_CLIENT_ID, ONENET_USERNAME, ONENET_PASSWORD))
							cloud_ok = 1;
						if (!local_ok && ESP8266_ConnectLocal())
							local_ok = 1;
					}
				}
			}
			else
			{
				retry_cnt = 0;
			}

			ShowLink(cloud_ok, local_ok);	/* 实时刷新连接状态 */
		}

		Delay_ms(200);
	}
}
