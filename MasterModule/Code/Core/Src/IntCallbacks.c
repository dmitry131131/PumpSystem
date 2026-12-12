#include "Board.h"
#include "BoardConfig.h"
#include "BusConnection.h"
#include "IntCallbacks.h"
#include "State.h"

// Idle gap in milliseconds used to regain alignment after a partial frame or error.
static const uint32_t UART_RX_GAP_MS = 25U;
// Scratch storage for the UART frame assembled by the receive callback.
static UartFrame uartRxMessage;
// Single-byte destination retained for the HAL interrupt-driven read.
static uint8_t uartRxByte;
// Number of bytes collected in the current UART frame.
static size_t uartRxSize;
// HAL tick in milliseconds of the last received byte or UART error.
static uint32_t uartRxLastTick;
// Suppresses input after a UART error until the next inter-byte gap.
static bool uartRxDropUntilGap;

// Arms a one-byte receive into the storage shared with the HAL callback.
HAL_StatusTypeDef startMonitorUartRx(UART_HandleTypeDef *huart) {
  return HAL_UART_Receive_IT(huart, &uartRxByte, 1U);
}

// Queues one FIFO0 data frame after checking that its standard ID identifies a pump.
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *can) {
  CanRxFrame frame = {};

  if (HAL_CAN_GetRxMessage(can, CAN_RX_FIFO0, &frame.header, frame.data) != HAL_OK) {
    return;
  }
  if (frame.header.IDE != CAN_ID_STD || frame.header.RTR != CAN_RTR_DATA ||
      frame.header.StdId < CAN_PUMP_REPLY_BASE ||
      frame.header.StdId > CAN_PUMP_REPLY_BASE + UINT8_MAX) {
    return;
  }
  if (frame.header.DLC < CAN_MIN_PAYLOAD_LENGTH || frame.header.DLC > CAN_MAX_PAYLOAD_LENGTH) {
    return;
  }

  // The next retry or poll can recover a reply dropped when the queue is full.
  fifo_add(canRxQueue, &frame);
}

// Captures the CAN1 HAL error flags for diagnostics.
void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *can) { canError = HAL_CAN_GetError(&hcan); }

// Toggles the LED and records a UART work flag when PB11 signals an event.
void HAL_GPIO_EXTI_Callback(uint16_t gpioPin) {
  HAL_GPIO_TogglePin(BOARD_LED_PORT, BOARD_LED_PIN);

  if (gpioPin != BOARD_WAKEUP_PIN) {
    return;
  }

  needUartActions = 1;
}

// Accumulates UART bytes into a frame and resets partial data after an idle gap.
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart) {
  // HAL can call this before its error callback. Leave recovery to that callback.
  if (huart != &huart1 || HAL_UART_GetError(huart) != HAL_UART_ERROR_NONE) {
    return;
  }

  const uint32_t now = HAL_GetTick();
  if (now - uartRxLastTick >= UART_RX_GAP_MS) {
    uartRxSize = 0;
    uartRxDropUntilGap = false;
  }
  uartRxLastTick = now;

  if (!uartRxDropUntilGap) {
    ((uint8_t *)&uartRxMessage)[uartRxSize++] = uartRxByte;
    if (uartRxSize == sizeof(uartRxMessage)) {
      fifo_add(uartRxQueue, &uartRxMessage);
      uartRxSize = 0;
    }
  }

  startMonitorUartRx(huart);
}

// Clears the STM32 UART error and waits for the next gap before collecting a frame.
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart) {
  if (huart != &huart1) {
    return;
  }

  uartRxSize = 0;
  uartRxLastTick = HAL_GetTick();
  uartRxDropUntilGap = true;
  HAL_UART_AbortReceive(huart);
  __HAL_UART_CLEAR_OREFLAG(huart); // Read SR and DR to clear STM32F1 RX errors.
  startMonitorUartRx(huart);
}

// Leaves the next transmission to the main loop, which polls the HAL state.
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart) { (void)huart; }
