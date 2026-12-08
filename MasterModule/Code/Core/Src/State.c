/**
 ******************************************************************************
 * @file    State.c
 * @brief   Defines the global application state declared in State.h.
 ******************************************************************************
 */

#include "State.h"

/* ------------------------------- CAN ------------------------------------- */

uint32_t canError = 0;
HAL_StatusTypeDef halError;
fifo_t canRxQueue = NULL;

/* ------------------------------- UART ------------------------------------ */

UartFrame uartTxFrame = {};
fifo_t uartRxQueue = NULL;
fifo_t uartTxQueue = NULL;

/* ----------------------------- Application ------------------------------- */

int registeredByMonitor = 0;

struct PumpList pumps = {};

int needUartActions = 0;
int needCanAction = 0;
