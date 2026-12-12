// Central configuration for the MasterModule board.
// Defines peripheral settings and the fixed pin assignments on the MasterModule PCB.
// BoardClockConfig.h defines the crystal frequency shared by Board, HAL, and CMSIS.
// Numeric constants ending in _NUM are derived from HAL constants.
// Pin assignment changes require matching updates in Board.c and IRQ.c.

#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include "BoardClockConfig.h"
#include "stm32f1xx_hal.h"

// Microcontroller
// STM32F103C8Tx, LQFP48, 64K FLASH / 20K RAM.
// Selected by the STM32F103xB build definition in CMakeLists.txt.

// Clocking
// 8 MHz external crystal -> PLL x9 -> 72 MHz SYSCLK.
// AHB /2 gives 36 MHz HCLK. APB1 and APB2 run undivided at 36 MHz.

#define BOARD_PLL_MUL RCC_PLL_MUL9
#define BOARD_PLL_MUL_NUM ((BOARD_PLL_MUL >> RCC_CFGR_PLLMULL_Pos) + 2U)
#define BOARD_SYSCLK_HZ (BOARD_HSE_HZ * BOARD_PLL_MUL_NUM) // System clock frequency in hertz.

#define BOARD_AHB_PRESC RCC_SYSCLK_DIV2
#define BOARD_APB1_PRESC RCC_HCLK_DIV1
#define BOARD_APB2_PRESC RCC_HCLK_DIV1

// Decode HAL prescalers. The static checks below reject unsupported values.
#define BOARD_AHB_DIV_NUM                                                                          \
  (BOARD_AHB_PRESC == RCC_SYSCLK_DIV1     ? 1U                                                     \
   : BOARD_AHB_PRESC == RCC_SYSCLK_DIV2   ? 2U                                                     \
   : BOARD_AHB_PRESC == RCC_SYSCLK_DIV4   ? 4U                                                     \
   : BOARD_AHB_PRESC == RCC_SYSCLK_DIV8   ? 8U                                                     \
   : BOARD_AHB_PRESC == RCC_SYSCLK_DIV16  ? 16U                                                    \
   : BOARD_AHB_PRESC == RCC_SYSCLK_DIV64  ? 64U                                                    \
   : BOARD_AHB_PRESC == RCC_SYSCLK_DIV128 ? 128U                                                   \
   : BOARD_AHB_PRESC == RCC_SYSCLK_DIV256 ? 256U                                                   \
                                          : 512U)
#define BOARD_APB_DIV_NUM(presc)                                                                   \
  ((presc) == RCC_HCLK_DIV1   ? 1U                                                                 \
   : (presc) == RCC_HCLK_DIV2 ? 2U                                                                 \
   : (presc) == RCC_HCLK_DIV4 ? 4U                                                                 \
   : (presc) == RCC_HCLK_DIV8 ? 8U                                                                 \
                              : 16U)
#define BOARD_APB1_DIV_NUM BOARD_APB_DIV_NUM(BOARD_APB1_PRESC)
#define BOARD_APB2_DIV_NUM BOARD_APB_DIV_NUM(BOARD_APB2_PRESC)

#define BOARD_FLASH_LATENCY FLASH_LATENCY_2

// Bus clock frequencies derived from the prescalers above.
#define BOARD_HCLK_HZ (BOARD_SYSCLK_HZ / BOARD_AHB_DIV_NUM) // AHB clock in hertz.
#define BOARD_APB1_HZ (BOARD_HCLK_HZ / BOARD_APB1_DIV_NUM)  // APB1 clock in hertz.
#define BOARD_APB2_HZ (BOARD_HCLK_HZ / BOARD_APB2_DIV_NUM)  // APB2 clock in hertz.

// CAN
// bxCAN runs on APB1. Dividing 36 MHz by 45 gives 800 kHz,
// and 1 + 13 + 2 time quanta per bit gives 50 kbit/s.

#define BOARD_CAN_PRESC 45U
#define BOARD_CAN_BS1 CAN_BS1_13TQ
#define BOARD_CAN_BS2 CAN_BS2_2TQ
#define BOARD_CAN_SJW CAN_SJW_1TQ
#define BOARD_CAN_BS1_NUM ((BOARD_CAN_BS1 >> CAN_BTR_TS1_Pos) + 1U)
#define BOARD_CAN_BS2_NUM ((BOARD_CAN_BS2 >> CAN_BTR_TS2_Pos) + 1U)
#define BOARD_CAN_SJW_NUM ((BOARD_CAN_SJW >> CAN_BTR_SJW_Pos) + 1U)

#define BOARD_CAN_BAUD 50000U
#define BOARD_CAN_TQ_PER_BIT (1U + BOARD_CAN_BS1_NUM + BOARD_CAN_BS2_NUM) // Includes the synchronization segment.
#define BOARD_CAN_BITRATE_HZ (BOARD_APB1_HZ / BOARD_CAN_PRESC / BOARD_CAN_TQ_PER_BIT)

// bxCAN operating settings.
#define BOARD_CAN_MODE CAN_MODE_NORMAL
#define BOARD_CAN_ABOM ENABLE                // Enables automatic bus-off recovery.
#define BOARD_CAN_AUTO_RETRANSMISSION ENABLE // Lets bxCAN retry unsuccessful transmissions.
#define BOARD_CAN_TXFP ENABLE                // Selects request order for queued transmit mailboxes.
#define BOARD_CAN_AUTO_WAKEUP DISABLE
#define BOARD_CAN_RX_FIFO_LOCKED DISABLE
#define BOARD_CAN_TTM DISABLE // Disables time-triggered communication mode.

// Filter bank for incoming frames from the pumps.
#define BOARD_CAN_FILTER_BANK 0U

// UART
// USART1 runs on APB2 (36 MHz) in 8N1 mode without hardware flow control.

#define BOARD_UART_BAUD 115200U
#define BOARD_UART_WORDLENGTH UART_WORDLENGTH_8B
#define BOARD_UART_STOPBITS UART_STOPBITS_1
#define BOARD_UART_PARITY UART_PARITY_NONE
#define BOARD_UART_MODE UART_MODE_TX_RX
#define BOARD_UART_FLOWCTL UART_HWCONTROL_NONE
#define BOARD_UART_OVERSAMPLING UART_OVERSAMPLING_16

// Pins
// The static checks below enforce the fixed pin assignments on the MasterModule PCB.

// PC13 drives the indicator LED.
#define BOARD_LED_PORT GPIOC
#define BOARD_LED_PIN GPIO_PIN_13

// PB11 is the bus signal input with EXTI on both edges and a pull-down.
#define BOARD_WAKEUP_PORT GPIOB
#define BOARD_WAKEUP_PIN GPIO_PIN_11
#define BOARD_WAKEUP_EXTI_MODE GPIO_MODE_IT_RISING_FALLING
#define BOARD_WAKEUP_PULL GPIO_PULLDOWN
#define BOARD_WAKEUP_EXTI_IRQ EXTI15_10_IRQn
#define BOARD_WAKEUP_NVIC_PRIO 0U
#define BOARD_WAKEUP_NVIC_SUBPRIO 0U

// CAN1 is remapped from PA11/PA12 to PB8/PB9.
#define BOARD_CAN_RX_PORT GPIOB
#define BOARD_CAN_RX_PIN GPIO_PIN_8
#define BOARD_CAN_TX_PORT GPIOB
#define BOARD_CAN_TX_PIN GPIO_PIN_9

// USART1 uses the default pins PA9 (TX) and PA10 (RX).
#define BOARD_UART_TX_PORT GPIOA
#define BOARD_UART_TX_PIN GPIO_PIN_9
#define BOARD_UART_RX_PORT GPIOA
#define BOARD_UART_RX_PIN GPIO_PIN_10

// Output speeds by pin function.
#define BOARD_GPIO_SPEED_FAST GPIO_SPEED_FREQ_HIGH // Alternate-function outputs for CAN and UART.
#define BOARD_GPIO_SPEED_LOW GPIO_SPEED_FREQ_LOW   // General-purpose output for the indicator LED.

// NVIC priorities
// HAL_Init sets the priority grouping to NVIC_PRIORITYGROUP_4.

#define BOARD_NVIC_PRIO_CAN_RX 1U // USB_LP_CAN1_RX0_IRQn.
// Both IRQs run HAL_CAN_IRQHandler() for CAN1 and must not preempt each other.
#define BOARD_NVIC_PRIO_CAN_SCE BOARD_NVIC_PRIO_CAN_RX
#define BOARD_NVIC_PRIO_UART 0U                     // USART1_IRQn.
#define BOARD_NVIC_PRIO_EXTI BOARD_WAKEUP_NVIC_PRIO // EXTI15_10_IRQn.

// SysTick priority is TICK_INT_PRIORITY (15) in stm32f1xx_hal_conf.h.

// Debugging
// RESET enables JTAG and SWD. JTAGDISABLE leaves SWD enabled and frees PA15/PB3/PB4.
// DISABLE turns off both interfaces. A reset is required to recover access.
#define BOARD_SWJ_CONFIG AFIO_MAPR_SWJ_CFG_RESET

// Static checks
// Use ASCII in diagnostic messages because GCC escapes non-ASCII bytes
// (for example, \37777777720), making the messages hard to read.

_Static_assert(IS_RCC_PLL_MUL(BOARD_PLL_MUL), "Invalid PLL multiplier");
_Static_assert(IS_RCC_HCLK(BOARD_AHB_PRESC), "Invalid AHB prescaler");
_Static_assert(IS_RCC_PCLK(BOARD_APB1_PRESC), "Invalid APB1 prescaler");
_Static_assert(IS_RCC_PCLK(BOARD_APB2_PRESC), "Invalid APB2 prescaler");
_Static_assert(BOARD_HSE_HZ >= 4000000U && BOARD_HSE_HZ <= 16000000U,
               "HSE crystal must be within 4..16 MHz");
_Static_assert(BOARD_SYSCLK_HZ >= 16000000U && BOARD_SYSCLK_HZ <= 72000000U,
               "PLL output must be within 16..72 MHz");
_Static_assert(BOARD_HCLK_HZ <= 72000000U, "HCLK exceeds 72 MHz");
_Static_assert(BOARD_APB1_HZ <= 36000000U, "APB1 exceeds 36 MHz");
_Static_assert(BOARD_APB2_HZ <= 72000000U, "APB2 exceeds 72 MHz");
_Static_assert(IS_FLASH_LATENCY(BOARD_FLASH_LATENCY), "Invalid Flash latency");
// For the 3.3 V board supply. Additional wait states are allowed.
_Static_assert(BOARD_FLASH_LATENCY >= (BOARD_HCLK_HZ > 48000000U   ? FLASH_LATENCY_2
                                       : BOARD_HCLK_HZ > 24000000U ? FLASH_LATENCY_1
                                                                   : FLASH_LATENCY_0),
               "Flash latency too low for HCLK");
_Static_assert(IS_CAN_PRESCALER(BOARD_CAN_PRESC), "Invalid CAN prescaler");
_Static_assert(IS_CAN_BS1(BOARD_CAN_BS1), "Invalid CAN BS1");
_Static_assert(IS_CAN_BS2(BOARD_CAN_BS2), "Invalid CAN BS2");
_Static_assert(IS_CAN_SJW(BOARD_CAN_SJW), "Invalid CAN SJW");
_Static_assert(IS_CAN_MODE(BOARD_CAN_MODE), "Invalid CAN mode");
_Static_assert(BOARD_CAN_BAUD > 0U && BOARD_CAN_BAUD <= 1000000U,
               "CAN bitrate must be within 1..1000000 bit/s");
_Static_assert(IS_CAN_FILTER_BANK_SINGLE(BOARD_CAN_FILTER_BANK), "Invalid CAN filter bank");

_Static_assert((BOARD_SYSCLK_HZ % BOARD_AHB_DIV_NUM) == 0U,
               "Invalid AHB divider: SYSCLK not divisible");

_Static_assert((BOARD_HCLK_HZ % BOARD_APB1_DIV_NUM) == 0U,
               "Invalid APB1 divider: HCLK not divisible");

_Static_assert((BOARD_HCLK_HZ % BOARD_APB2_DIV_NUM) == 0U,
               "Invalid APB2 divider: HCLK not divisible");

_Static_assert((BOARD_APB1_HZ % (BOARD_CAN_PRESC * BOARD_CAN_TQ_PER_BIT)) == 0U,
               "CAN timing does not divide APB1 clock evenly");

_Static_assert(BOARD_CAN_BITRATE_HZ == BOARD_CAN_BAUD, "Computed CAN bitrate != BOARD_CAN_BAUD");

_Static_assert(BOARD_CAN_TQ_PER_BIT >= 8U && BOARD_CAN_TQ_PER_BIT <= 25U,
               "CAN time quanta per bit must be within 8..25");

_Static_assert(BOARD_CAN_SJW_NUM <= BOARD_CAN_BS2_NUM, "CAN SJW must not exceed BS2");

_Static_assert(BOARD_UART_BAUD > 0U && IS_UART_BAUDRATE(BOARD_UART_BAUD), "Invalid UART baud rate");
_Static_assert((UART_BRR_SAMPLING16(BOARD_APB2_HZ, BOARD_UART_BAUD)) >= 16U &&
                   (UART_BRR_SAMPLING16(BOARD_APB2_HZ, BOARD_UART_BAUD)) <= 65535U,
               "UART BRR out of range for APB2 with oversampling 16");

// Pin assignments and IRQ handlers are specific to this board.
_Static_assert((uintptr_t)BOARD_LED_PORT == GPIOC_BASE && BOARD_LED_PIN == GPIO_PIN_13,
               "LED routing must be PC13");
_Static_assert((uintptr_t)BOARD_WAKEUP_PORT == GPIOB_BASE && BOARD_WAKEUP_PIN == GPIO_PIN_11 &&
                   BOARD_WAKEUP_EXTI_IRQ == EXTI15_10_IRQn,
               "Wakeup routing must be PB11 / EXTI15_10");
_Static_assert((uintptr_t)BOARD_CAN_RX_PORT == GPIOB_BASE && BOARD_CAN_RX_PIN == GPIO_PIN_8 &&
                   (uintptr_t)BOARD_CAN_TX_PORT == GPIOB_BASE && BOARD_CAN_TX_PIN == GPIO_PIN_9,
               "CAN1 routing must be PB8/PB9 with remap 2");
_Static_assert((uintptr_t)BOARD_UART_TX_PORT == GPIOA_BASE && BOARD_UART_TX_PIN == GPIO_PIN_9 &&
                   (uintptr_t)BOARD_UART_RX_PORT == GPIOA_BASE && BOARD_UART_RX_PIN == GPIO_PIN_10,
               "USART1 routing must be PA9/PA10 without remap");
_Static_assert(BOARD_UART_WORDLENGTH == UART_WORDLENGTH_8B &&
                   BOARD_UART_STOPBITS == UART_STOPBITS_1 &&
                   BOARD_UART_PARITY == UART_PARITY_NONE && BOARD_UART_MODE == UART_MODE_TX_RX &&
                   BOARD_UART_FLOWCTL == UART_HWCONTROL_NONE &&
                   BOARD_UART_OVERSAMPLING == UART_OVERSAMPLING_16,
               "UART transport requires 8N1 TX/RX without flow control, oversampling 16");
_Static_assert(BOARD_NVIC_PRIO_CAN_RX < 16U && BOARD_NVIC_PRIO_CAN_SCE < 16U &&
                   BOARD_NVIC_PRIO_UART < 16U && BOARD_WAKEUP_NVIC_PRIO < 16U &&
                   TICK_INT_PRIORITY < 16U && BOARD_WAKEUP_NVIC_SUBPRIO == 0U,
               "Invalid priority for NVIC_PRIORITYGROUP_4");
_Static_assert(BOARD_SWJ_CONFIG == AFIO_MAPR_SWJ_CFG_RESET ||
                   BOARD_SWJ_CONFIG == AFIO_MAPR_SWJ_CFG_JTAGDISABLE ||
                   BOARD_SWJ_CONFIG == AFIO_MAPR_SWJ_CFG_DISABLE,
               "Invalid SWJ configuration");

#endif /* BOARD_CONFIG_H */
