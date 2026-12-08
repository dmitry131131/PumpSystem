#include "Board.h"
#include "BoardConfig.h"

#include "BusConnection.h"
#include "BusConnectionConfig.h"
#include "CANRuntime.h"
#include "Device.h"
#include "FIFO.h"
#include "IntCallbacks.h"
#include "State.h"
#include "UART.h"
#include "UARTRuntime.h"

// Limits and filter settings applied during application startup.
enum {
  PUMP_REGISTRY_CAPACITY = 16, // Number of pump records the master can hold.
  FRAME_QUEUE_CAPACITY = 64,   // Number of frames each CAN RX or UART queue can hold.
  PUMP_REPLY_ID_MASK = 0x700U, // Tests the pump-originated prefix while ignoring the pump address.
  CAN_FILTER_STD_ID_SHIFT = 5 // Packs the 11-bit standard ID into the bxCAN filter's high half.
};

// Allocates the pump registry and frame queues before enabling interrupts.
static void initApplicationQueues(void) {
  if (initPumpList(&pumps, PUMP_REGISTRY_CAPACITY) != 0) {
    haltOnBoardError();
  }

  canRxQueue = fifo_create(FRAME_QUEUE_CAPACITY, sizeof(CanRxFrame));

  uartRxQueue = fifo_create(FRAME_QUEUE_CAPACITY, sizeof(UartFrame));
  uartTxQueue = fifo_create(FRAME_QUEUE_CAPACITY, sizeof(UartFrame));

  if (!canRxQueue || !uartRxQueue || !uartTxQueue) {
    haltOnBoardError();
  }
}

// Filters for pump-originated CAN frames and enables the CAN receive interrupts.
static void startCan(void) {
  // Pump-originated CAN frames use the pump ID in the low eight bits.
  CAN_FilterTypeDef filterConfig;
  filterConfig.FilterBank = BOARD_CAN_FILTER_BANK;
  filterConfig.FilterMode = CAN_FILTERMODE_IDMASK;
  filterConfig.FilterScale = CAN_FILTERSCALE_32BIT;
  filterConfig.FilterIdLow = 0;
  filterConfig.FilterIdHigh = CAN_PUMP_REPLY_BASE << CAN_FILTER_STD_ID_SHIFT;
  filterConfig.FilterMaskIdLow = CAN_ID_EXT | CAN_RTR_REMOTE;
  filterConfig.FilterMaskIdHigh = PUMP_REPLY_ID_MASK << CAN_FILTER_STD_ID_SHIFT;
  filterConfig.FilterFIFOAssignment = CAN_RX_FIFO0;
  filterConfig.FilterActivation = ENABLE;

  if (HAL_CAN_ConfigFilter(&hcan, &filterConfig) != HAL_OK) {
    haltOnBoardError();
  }

  halError = HAL_CAN_Start(&hcan);
  halError = HAL_CAN_ActivateNotification(&hcan, CAN_IT_RX_FIFO0_MSG_PENDING | CAN_IT_ERROR |
                                                     CAN_IT_BUSOFF | CAN_IT_LAST_ERROR_CODE);
}

// Brings up the board and services Monitor and pump traffic continuously.
int main(void) {
  initBoard();
  initApplicationQueues();
  startCan();
  HAL_GPIO_WritePin(BOARD_LED_PORT, BOARD_LED_PIN, GPIO_PIN_SET);

  if (startMonitorUartRx(&huart1) != HAL_OK) {
    haltOnBoardError();
  }

  while (1) {
    serviceUart(&huart1, uartRxQueue, uartTxQueue);

    // The registration LED is active low.
    HAL_GPIO_WritePin(BOARD_LED_PORT, BOARD_LED_PIN,
                      registeredByMonitor ? GPIO_PIN_RESET : GPIO_PIN_SET);

    // TODO: Handle CAN errors and bus-off recovery here.
    serviceCan(&hcan, canRxQueue);
  }

  freePumpList(&pumps);
}
