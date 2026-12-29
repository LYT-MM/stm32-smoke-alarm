#include "stm32f10x.h"
#include <math.h>
#include "Delay.h"

/* MQ-2 AO 接 PA1(ADC1_IN1)。
 * MQ-2 模块用 5V 供电时 AO 最高 5V，PA1 不耐 5V，必须分压：
 *   AO --10k-- PA1 --10k-- GND   （分压比 2，满量程 2.5V）
 * 如果模块用 3.3V 供电、直连 PA1，把 MQ2_DIV 改成 1.0、MQ2_VC 改成 3.3。
 */
#define MQ2_VC			5.0f	/* 模块供电电压 */
#define MQ2_DIV			2.0f	/* 分压比 = AO电压 / PA0电压 */
#define MQ2_RL			10.0f	/* 模块上的负载电阻，单位 kΩ */
#define MQ2_CLEAN_RATIO	9.83f	/* 洁净空气中 Rs/R0 的典型值 */

#define ADC_SAMPLES		10
#define SMOKE_ADC_CH	ADC_Channel_1	/* PA1；改回 PA0 用 ADC_Channel_0 */

static float R0 = 10.0f;

/* 初始化：PA1 设为模拟输入，ADC1 单通道、软件触发，并做上电校准 */
void SmokeSensor_Init(void)
{
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_ADC1, ENABLE);
	RCC_ADCCLKConfig(RCC_PCLK2_Div6);	/* 72 / 6 = 12MHz */

	GPIO_InitTypeDef GPIO_InitStructure;
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AIN;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_1;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(GPIOA, &GPIO_InitStructure);

	ADC_InitTypeDef ADC_InitStructure;
	ADC_InitStructure.ADC_Mode = ADC_Mode_Independent;
	ADC_InitStructure.ADC_ScanConvMode = DISABLE;
	ADC_InitStructure.ADC_ContinuousConvMode = DISABLE;
	ADC_InitStructure.ADC_ExternalTrigConv = ADC_ExternalTrigConv_None;
	ADC_InitStructure.ADC_DataAlign = ADC_DataAlign_Right;
	ADC_InitStructure.ADC_NbrOfChannel = 1;
	ADC_Init(ADC1, &ADC_InitStructure);

	ADC_Cmd(ADC1, ENABLE);
	ADC_TempSensorVrefintCmd(ENABLE);	/* 打开内部参考电压通道，用于自检 */
	ADC_ResetCalibration(ADC1);
	while (ADC_GetResetCalibrationStatus(ADC1));
	ADC_StartCalibration(ADC1);
	while (ADC_GetCalibrationStatus(ADC1));
}

/* 读取指定 ADC 通道一次：配置通道 → 软件启动 → 等待转换完成 → 返回结果 */
static uint16_t SmokeSensor_ReadChannel(uint8_t channel, uint8_t sample_time)
{
	ADC_RegularChannelConfig(ADC1, channel, 1, sample_time);
	ADC_SoftwareStartConvCmd(ADC1, ENABLE);
	while (ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) == RESET);
	return ADC_GetConversionValue(ADC1);
}

/* 读取烟雾传感器通道的原始 ADC 值（0~4095） */
uint16_t SmokeSensor_ReadADC(void)
{
	return SmokeSensor_ReadChannel(SMOKE_ADC_CH, ADC_SampleTime_55Cycles5);
}

/* 读取芯片内部 1.2V 基准电压对应的 ADC 值（自检/调试用） */
uint16_t SmokeSensor_ReadVref(void)
{
	return SmokeSensor_ReadChannel(ADC_Channel_17, ADC_SampleTime_239Cycles5);
}

/* 把 ADC 值换算成传感器 AO 实际电压（还原分压，单位 V） */
static float SmokeSensor_GetVoltage(void)
{
	return (float)SmokeSensor_ReadADC() * 3.3f / 4095.0f * MQ2_DIV;
}

/* 由输出电压计算传感器内阻 Rs（kΩ）：Rs = (Vc - Vout) / Vout * RL */
static float RsFromVoltage(float v)
{
	if (v < 0.05f) v = 0.05f;
	if (v > MQ2_VC - 0.05f) v = MQ2_VC - 0.05f;
	return (MQ2_VC - v) / v * MQ2_RL;
}

/* 标定 R0：在洁净空气中采样 20 次取平均，按 Rs/R0≈9.83 反推基准电阻 */
void SmokeSensor_Calibrate(void)
{
	uint8_t i;
	float rs = 0.0f;

	for (i = 0; i < 20; i++)
	{
		rs += RsFromVoltage(SmokeSensor_GetVoltage());
		Delay_ms(10);
	}
	rs /= 20.0f;

	R0 = rs / MQ2_CLEAN_RATIO;
	if (R0 < 1.0f) R0 = 1.0f;
}

/* 读取浓度：10 次采样取平均 → 算 Rs/R0 → 按 MQ-2 曲线换算 ppm（限幅 0~9999） */
float SmokeSensor_GetPPM(void)
{
	uint8_t i;
	float v = 0.0f;
	float ratio;
	float ppm;

	for (i = 0; i < ADC_SAMPLES; i++)
	{
		v += SmokeSensor_GetVoltage();
	}
	v /= (float)ADC_SAMPLES;

	ratio = RsFromVoltage(v) / R0;
	if (ratio < 0.01f) ratio = 0.01f;

	ppm = powf(50.0f / ratio, 2.17f);
	if (ppm > 9999.0f) ppm = 9999.0f;

	return ppm;
}
