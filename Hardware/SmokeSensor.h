#ifndef __SMOKESENSOR_H
#define __SMOKESENSOR_H
void SmokeSensor_Init(void);
void SmokeSensor_Calibrate(void);
uint16_t SmokeSensor_ReadADC(void);
uint16_t SmokeSensor_ReadVref(void);
float SmokeSensor_GetPPM(void);

#endif
