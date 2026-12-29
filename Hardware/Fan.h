#ifndef __FAN_H
#define __FAN_H

/* 继电器触发方式：1 = 高电平吸合，0 = 低电平吸合（模块上一般印着） */
#define FAN_ACTIVE_HIGH		1

void Fan_Init(void);
void Fan_ON(void);
void Fan_OFF(void);

#endif
