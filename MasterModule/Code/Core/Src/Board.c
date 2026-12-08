/**
 ******************************************************************************
 * @file    Board.c
 * @brief   MasterModule board initialization.
 *
 * BoardConfig.h supplies all configuration values.
 ******************************************************************************
 */

#include "Board.h"
#include "BoardConfig.h"

/* ============================ Peripheral handles ========================= */

CAN_HandleTypeDef hcan;
UART_HandleTypeDef huart1;

/* ============================ Private prototypes ========================= */

// Configure the external oscillator, PLL, and bus clocks.
static void initBoardClock(void);
// Configure the indicator LED and the bus signal input.
static void initBoardGpio(void);
// Configure CAN1 bus timing and behavior.
static void initBoardCan(void);
// Configure USART1 for the Monitor connection.
static void initBoardUart(void);

/* =============================== HAL MSP hooks =========================== */

/**
 * @brief  Enables AFIO and PWR clocks and releases debug pins according to the SWJ setting.
 */
void HAL_MspInit(void) {
  __HAL_RCC_AFIO_CLK_ENABLE();
  __HAL_RCC_PWR_CLK_ENABLE();

  /* SWJ_CFG readback is undefined, so always write the configured mode. */
  MODIFY_REG(AFIO->MAPR, AFIO_MAPR_SWJ_CFG, BOARD_SWJ_CONFIG);
}

/**
 * @brief  Configures the CAN1 clock, pins PB8/PB9, remapping, and NVIC priorities.
 */
void HAL_CAN_MspInit(CAN_HandleTypeDef *can) {
  GPIO_InitTypeDef gpioConfig = {0};

  if (can->Instance != CAN1) {
    return;
  }

  __HAL_RCC_CAN1_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /** CAN GPIO Configuration
   * PB8 ------> CAN_RX
   * PB9 ------> CAN_TX
   */
  gpioConfig.Pin = BOARD_CAN_RX_PIN;
  gpioConfig.Mode = GPIO_MODE_INPUT;
  gpioConfig.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(BOARD_CAN_RX_PORT, &gpioConfig);

  gpioConfig.Pin = BOARD_CAN_TX_PIN;
  gpioConfig.Mode = GPIO_MODE_AF_PP;
  gpioConfig.Speed = BOARD_GPIO_SPEED_FAST;
  HAL_GPIO_Init(BOARD_CAN_TX_PORT, &gpioConfig);

  /* Remap bxCAN from the default PA11/PA12 pins to PB8/PB9. */
  /* This HAL version's remap macro affects SWJ_CFG, so set both fields explicitly. */
  MODIFY_REG(AFIO->MAPR, AFIO_MAPR_CAN_REMAP | AFIO_MAPR_SWJ_CFG,
             AFIO_MAPR_CAN_REMAP_REMAP2 | BOARD_SWJ_CONFIG);

  HAL_NVIC_SetPriority(USB_LP_CAN1_RX0_IRQn, BOARD_NVIC_PRIO_CAN_RX, 0U);
  HAL_NVIC_EnableIRQ(USB_LP_CAN1_RX0_IRQn);
  HAL_NVIC_SetPriority(CAN1_SCE_IRQn, BOARD_NVIC_PRIO_CAN_SCE, 0U);
  HAL_NVIC_EnableIRQ(CAN1_SCE_IRQn);
}

/**
 * @brief  Deinitializes the CAN1 MSP.
 */
void HAL_CAN_MspDeInit(CAN_HandleTypeDef *can) {
  if (can->Instance != CAN1) {
    return;
  }

  __HAL_RCC_CAN1_CLK_DISABLE();
  HAL_GPIO_DeInit(BOARD_CAN_RX_PORT, BOARD_CAN_RX_PIN);
  HAL_GPIO_DeInit(BOARD_CAN_TX_PORT, BOARD_CAN_TX_PIN);
  HAL_NVIC_DisableIRQ(USB_LP_CAN1_RX0_IRQn);
  HAL_NVIC_DisableIRQ(CAN1_SCE_IRQn);
}

/**
 * @brief  Configures the USART1 clock, pins PA9/PA10, and NVIC priority.
 */
void HAL_UART_MspInit(UART_HandleTypeDef *huart) {
  GPIO_InitTypeDef gpioConfig = {0};

  if (huart->Instance != USART1) {
    return;
  }

  MODIFY_REG(AFIO->MAPR, AFIO_MAPR_USART1_REMAP | AFIO_MAPR_SWJ_CFG, BOARD_SWJ_CONFIG);
  __HAL_RCC_USART1_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  /** USART1 GPIO Configuration
   * PA9 ------> USART1_TX
   * PA10 ------> USART1_RX
   */
  gpioConfig.Pin = BOARD_UART_TX_PIN;
  gpioConfig.Mode = GPIO_MODE_AF_PP;
  gpioConfig.Speed = BOARD_GPIO_SPEED_FAST;
  HAL_GPIO_Init(BOARD_UART_TX_PORT, &gpioConfig);

  gpioConfig.Pin = BOARD_UART_RX_PIN;
  gpioConfig.Mode = GPIO_MODE_INPUT;
  gpioConfig.Pull = GPIO_PULLUP; // Keep RX at UART idle when the adapter is disconnected.
  HAL_GPIO_Init(BOARD_UART_RX_PORT, &gpioConfig);

  HAL_NVIC_SetPriority(USART1_IRQn, BOARD_NVIC_PRIO_UART, 0U);
  HAL_NVIC_EnableIRQ(USART1_IRQn);
}

/**
 * @brief  Deinitializes the USART1 MSP.
 */
void HAL_UART_MspDeInit(UART_HandleTypeDef *huart) {
  if (huart->Instance != USART1) {
    return;
  }

  __HAL_RCC_USART1_CLK_DISABLE();
  HAL_GPIO_DeInit(BOARD_UART_TX_PORT, BOARD_UART_TX_PIN);
  HAL_GPIO_DeInit(BOARD_UART_RX_PORT, BOARD_UART_RX_PIN);
  HAL_NVIC_DisableIRQ(USART1_IRQn);
}

/* ================================ Initialization ========================= */

// Initialize HAL and board peripherals in dependency order.
void initBoard(void) {
  HAL_Init();
  initBoardClock();
  initBoardGpio();
  initBoardCan();
  initBoardUart();
}

/**
 * @brief  Uses an 8 MHz HSE and PLL x9 for a 72 MHz SYSCLK.
 *         HCLK is 36 MHz (AHB /2), and PCLK1 and PCLK2 are both 36 MHz.
 */
static void initBoardClock(void) {
  RCC_OscInitTypeDef oscillatorConfig = {0};
  RCC_ClkInitTypeDef clockConfig = {0};

  /* Use the external crystal (HSE) as the PLL source.
     HSI is already enabled after reset. Omitting it from OscillatorType
     leaves it untouched by HAL, as in the original code. */
  oscillatorConfig.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  oscillatorConfig.HSEState = RCC_HSE_ON;
  oscillatorConfig.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  oscillatorConfig.HSIState = RCC_HSI_ON;
  oscillatorConfig.PLL.PLLState = RCC_PLL_ON;
  oscillatorConfig.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  oscillatorConfig.PLL.PLLMUL = BOARD_PLL_MUL;
  if (HAL_RCC_OscConfig(&oscillatorConfig) != HAL_OK) {
    haltOnBoardError();
  }

  /* Bus clocks use the PLL for SYSCLK with AHB /2, APB1 /1, and APB2 /1. */
  clockConfig.ClockType =
      RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  clockConfig.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  clockConfig.AHBCLKDivider = BOARD_AHB_PRESC;
  clockConfig.APB1CLKDivider = BOARD_APB1_PRESC;
  clockConfig.APB2CLKDivider = BOARD_APB2_PRESC;

  if (HAL_RCC_ClockConfig(&clockConfig, BOARD_FLASH_LATENCY) != HAL_OK) {
    haltOnBoardError();
  }
}

/**
 * @brief  Configures the PC13 LED and the PB11 EXTI input for the bus signal.
 *
 * The CAN (PB8/PB9) and UART (PA9/PA10) MSP hooks configure their own pins
 * when the peripherals are initialized.
 */
static void initBoardGpio(void) {
  GPIO_InitTypeDef gpioConfig = {0};

  /* Enable the GPIO ports used by the fixed MasterModule PCB layout. */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  /* Configure the LED as an output with a low initial level. */
  HAL_GPIO_WritePin(BOARD_LED_PORT, BOARD_LED_PIN, GPIO_PIN_RESET);

  gpioConfig.Pin = BOARD_LED_PIN;
  gpioConfig.Mode = GPIO_MODE_OUTPUT_PP;
  gpioConfig.Pull = GPIO_NOPULL;
  gpioConfig.Speed = BOARD_GPIO_SPEED_LOW;
  HAL_GPIO_Init(BOARD_LED_PORT, &gpioConfig);

  /* Configure the bus signal input with EXTI on both edges and a pull-down. */
  gpioConfig.Pin = BOARD_WAKEUP_PIN;
  gpioConfig.Mode = BOARD_WAKEUP_EXTI_MODE;
  gpioConfig.Pull = BOARD_WAKEUP_PULL;
  HAL_GPIO_Init(BOARD_WAKEUP_PORT, &gpioConfig);

  HAL_NVIC_SetPriority(BOARD_WAKEUP_EXTI_IRQ, BOARD_WAKEUP_NVIC_PRIO, BOARD_WAKEUP_NVIC_SUBPRIO);
  HAL_NVIC_EnableIRQ(BOARD_WAKEUP_EXTI_IRQ);
}

/**
 * @brief  Initializes CAN1 at 50 kbit/s using the timing in BoardConfig.h.
 */
static void initBoardCan(void) {
  hcan.Instance = CAN1;
  hcan.Init.Prescaler = BOARD_CAN_PRESC;
  hcan.Init.Mode = BOARD_CAN_MODE;
  hcan.Init.SyncJumpWidth = BOARD_CAN_SJW;
  hcan.Init.TimeSeg1 = BOARD_CAN_BS1;
  hcan.Init.TimeSeg2 = BOARD_CAN_BS2;
  hcan.Init.TimeTriggeredMode = BOARD_CAN_TTM;
  hcan.Init.AutoBusOff = BOARD_CAN_ABOM;
  hcan.Init.AutoWakeUp = BOARD_CAN_AUTO_WAKEUP;
  hcan.Init.AutoRetransmission = BOARD_CAN_AUTO_RETRANSMISSION;
  hcan.Init.ReceiveFifoLocked = BOARD_CAN_RX_FIFO_LOCKED;
  hcan.Init.TransmitFifoPriority = BOARD_CAN_TXFP;
  if (HAL_CAN_Init(&hcan) != HAL_OK) {
    haltOnBoardError();
  }
}

/**
 * @brief  Initializes USART1 at 115200 baud in 8N1 mode using BoardConfig.h.
 */
static void initBoardUart(void) {
  huart1.Instance = USART1;
  huart1.Init.BaudRate = BOARD_UART_BAUD;
  huart1.Init.WordLength = BOARD_UART_WORDLENGTH;
  huart1.Init.StopBits = BOARD_UART_STOPBITS;
  huart1.Init.Parity = BOARD_UART_PARITY;
  huart1.Init.Mode = BOARD_UART_MODE;
  huart1.Init.HwFlowCtl = BOARD_UART_FLOWCTL;
  huart1.Init.OverSampling = BOARD_UART_OVERSAMPLING;
  if (HAL_UART_Init(&huart1) != HAL_OK) {
    haltOnBoardError();
  }
}

// Disable interrupts and halt after an unrecoverable board error.
void haltOnBoardError(void) {
  __disable_irq();
  while (1) {
  }
}

#ifdef USE_FULL_ASSERT
/**
 * @brief  Handles failed assertions for invalid parameters.
 * @param  file Source file name
 * @param  line Source line number
 */
void assert_failed(uint8_t *file, uint32_t line) {
  (void)file;
  (void)line;
}
#endif /* USE_FULL_ASSERT */
