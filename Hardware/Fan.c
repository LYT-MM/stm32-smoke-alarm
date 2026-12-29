#include "stm32f10x.h"
#include "Fan.h"

/* 初始化：PB13 推挽输出，默认关闭风扇 */
void Fan_Init(void)
{
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

	GPIO_InitTypeDef GPIO_InitStructure;
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_13;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(GPIOB, &GPIO_InitStructure);

	Fan_OFF();
}

/* 打开风扇：按 FAN_ACTIVE_HIGH 选择高/低电平使继电器吸合 */
void Fan_ON(void)
{
#if FAN_ACTIVE_HIGH
	GPIO_SetBits(GPIOB, GPIO_Pin_13);
#else
	GPIO_ResetBits(GPIOB, GPIO_Pin_13);
#endif
}

/* 关闭风扇：按 FAN_ACTIVE_HIGH 选择高/低电平使继电器断开 */
void Fan_OFF(void)
{
#if FAN_ACTIVE_HIGH
	GPIO_ResetBits(GPIOB, GPIO_Pin_13);
#else
	GPIO_SetBits(GPIOB, GPIO_Pin_13);
#endif
}
