#include "stm32f10x.h"

/* PB12 没有硬件 PWM 通道，用 TIM2 更新中断（5kHz）翻转引脚，得到 2.5kHz 方波 */
static volatile uint8_t Buzzer_Running = 0;

/* 初始化：PB12 推挽输出；TIM2 设置 5kHz 更新中断用于翻转引脚 */
void Buzzer_Init(void)
{
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);

	GPIO_InitTypeDef GPIO_InitStructure;
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_12;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(GPIOB, &GPIO_InitStructure);
	GPIO_SetBits(GPIOB, GPIO_Pin_12);

	/* 72MHz / 72 = 1MHz，ARR = 199 -> 5kHz 中断 */
	TIM_TimeBaseInitTypeDef TIM_TimeBaseInitStructure;
	TIM_TimeBaseInitStructure.TIM_ClockDivision = TIM_CKD_DIV1;
	TIM_TimeBaseInitStructure.TIM_CounterMode = TIM_CounterMode_Up;
	TIM_TimeBaseInitStructure.TIM_Period = 199;
	TIM_TimeBaseInitStructure.TIM_Prescaler = 71;
	TIM_TimeBaseInitStructure.TIM_RepetitionCounter = 0;
	TIM_TimeBaseInit(TIM2, &TIM_TimeBaseInitStructure);

	TIM_ClearFlag(TIM2, TIM_FLAG_Update);
	TIM_ITConfig(TIM2, TIM_IT_Update, ENABLE);

	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
	NVIC_InitTypeDef NVIC_InitStructure;
	NVIC_InitStructure.NVIC_IRQChannel = TIM2_IRQn;
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 1;
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
	NVIC_Init(&NVIC_InitStructure);

	TIM_Cmd(TIM2, ENABLE);
}

/* 打开蜂鸣器：置运行标志，由 TIM2 中断持续翻转引脚产生方波 */
void Buzzer_ON(void)
{
	Buzzer_Running = 1;
}

/* 关闭蜂鸣器：清标志并把 PB12 拉高，引脚不再翻转即静音 */
void Buzzer_OFF(void)
{
	Buzzer_Running = 0;
	GPIO_SetBits(GPIOB, GPIO_Pin_12);
}

/* TIM2 更新中断（5kHz）：运行状态下每 200us 翻转一次 PB12，输出 2.5kHz 方波 */
void TIM2_IRQHandler(void)
{
	if (TIM_GetITStatus(TIM2, TIM_IT_Update) == SET)
	{
		if (Buzzer_Running)
		{
			if (GPIO_ReadOutputDataBit(GPIOB, GPIO_Pin_12))
				GPIO_ResetBits(GPIOB, GPIO_Pin_12);
			else
				GPIO_SetBits(GPIOB, GPIO_Pin_12);
		}
		TIM_ClearITPendingBit(TIM2, TIM_IT_Update);
	}
}
