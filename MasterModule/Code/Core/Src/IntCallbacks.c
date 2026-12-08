#include "Board.h"
#include "BoardConfig.h"
#include "BusConnection.h"
#include "IntCallbacks.h"
#include "State.h"

// A complete 11-byte frame at 115200 baud takes about 1 ms on the wire.
static const uint32_t UART_RX_GAP_MS = 25U;
static UartFrame uartRxMessage;
static uint8_t uartRxByte;
static size_t uartRxSize;
static uint32_t uartRxLastTick;
static bool uartRxDropUntilGap;

// Arm a one-byte receive into the storage shared with the HAL callback.
HAL_StatusTypeDef startMonitorUartRx(UART_HandleTypeDef *huart) {
  return HAL_UART_Receive_IT(huart, &uartRxByte, 1U);
}

/**
 * @brief  Handles a new frame in CAN FIFO0.
 *         Accepts replies whose CAN IDs identify the sending pump.
 */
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

  // A dropped response is recovered by the command timeout or next poll.
  fifo_add(canRxQueue, &frame);
}

/**
 * @brief  Handles CAN bus errors, including error-passive and bus-off states.
 */
void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *can) { canError = HAL_CAN_GetError(&hcan); }

/**
 * @brief  Handles the EXTI event for the bus signal on PB11.
 *         Toggles the LED and requests processing of the UART queue.
 */
void HAL_GPIO_EXTI_Callback(uint16_t gpioPin) {
  HAL_GPIO_TogglePin(BOARD_LED_PORT, BOARD_LED_PIN);

  if (gpioPin != BOARD_WAKEUP_PIN) {
    return;
  }

  needUartActions = 1;
}

/**
 * @brief  Accumulate UART bytes into a frame and discard incomplete bursts after a gap.
 */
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

// Clear the STM32 UART error and wait for the next gap before collecting a frame.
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

/**
 * @brief  Handles completion of a UART transmission.
 *         The main loop starts the next frame when the HAL reports ready.
 */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart) { (void)huart; }
