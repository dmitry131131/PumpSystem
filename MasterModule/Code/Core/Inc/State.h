/**
 ******************************************************************************
 * @file    State.h
 * @brief   Global application state for MasterModule.
 *
 * Interrupt callbacks and the main loop share the peripheral queues.
 ******************************************************************************
 */

#ifndef STATE_H
#define STATE_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

#include "Device.h"
#include "FIFO.h"
#include "UART.h"

/* ------------------------------- CAN ------------------------------------- */

/* Most recent CAN error (see HAL_CAN_ErrorCallback) */
extern uint32_t canError;

/* Status of the most recent HAL operation, retained for debugging */
extern HAL_StatusTypeDef halError;

/* Queue of received CAN frames */
extern fifo_t canRxQueue;

/* ------------------------------- UART ------------------------------------ */

/* Buffer for the in-progress interrupt-driven UART transmission. */
extern UartFrame uartTxFrame;

// Complete UART frames produced by the receive interrupt.
extern fifo_t uartRxQueue;
// UART frames waiting for transmission to Monitor.
extern fifo_t uartTxQueue;

/* ----------------------------- Application ------------------------------- */

/* Set to 1 when Monitor has registered the master over UART. */
extern int registeredByMonitor;

/* Registry of connected pumps */
extern struct PumpList pumps;

/* Flags set by interrupt handlers to request work from the main loop */
extern int needUartActions;
extern int needCanAction;

#ifdef __cplusplus
}
#endif

#endif /* STATE_H */
