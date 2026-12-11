#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

// Mic dan speaker satu clock, jadi sample rate harus sama
#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 16000

#define AUDIO_I2S_GPIO_BCLK GPIO_NUM_14   // MAX BCLK + INMP SCK
#define AUDIO_I2S_GPIO_WS   GPIO_NUM_15   // MAX LRC  + INMP WS
#define AUDIO_I2S_GPIO_DOUT GPIO_NUM_12   // ke MAX DIN
#define AUDIO_I2S_GPIO_DIN  GPIO_NUM_13   // dari INMP SD

#define TALK_BUTTON_GPIO    GPIO_NUM_2    // tombol ke GND
#define FLASH_LED_GPIO      GPIO_NUM_4    // LED flash (putih), tanda status dan joget

// Servo 360
#define SERVO_LEFT_GPIO     GPIO_NUM_1    // pin U0T (TX), servo kiri
#define SERVO_RIGHT_GPIO    GPIO_NUM_3    // pin U0R (RX), servo kanan
#define SERVO_LEFT_REVERSED  false
#define SERVO_RIGHT_REVERSED true         // dibalik karena servo dipasang berhadapan
#define SERVO_SPEED_US      400           // kecepatan: 100 (pelan) sampai 500 (penuh)
#define MOVE_STRAIGHT_MS    600           // lama gerak maju/mundur
#define MOVE_TURN_MS        350           // lama gerak belok kiri/kanan

#endif
