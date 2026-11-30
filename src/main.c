#include "ch32fun.h"
#include <stdint.h>

// ============================================================================
// CONFIGURAÇÕES DE CALIBRAÇÃO (AJUSTE FINO COM MULTÍMETRO NA BANCADA)
// ============================================================================
#define OLED_ADDR       0x3C    // Endereço I2C padrão do SSD1306 (7 bits)
#define VREF_MV         3300    // Tensão real do regulador AMS1117 em mV (ex: 3300)

// Divisor de tensão: 6.8k + 5.1k -> Razão = (6800 + 5100) / 5100 = 2.3333
// Multiplicamos por 2333 e dividimos por 1000 para evitar float
#define V_DIV_NUM       2333
#define V_DIV_DEN       1000

// Corrente: Shunt 0.1 ohm * Ganho 10.2157 (47k / 5.1k + 1) = 1.02157 V/A
// 1 A na bancada gera 1021.6 mV no ADC -> I(mA) = V_adc(mV) * 1000 / 1022
#define I_CAL_NUM       1000
#define I_CAL_DEN       1022

// ============================================================================
// FONTE 5x7 COMPACTA (NÚMEROS E CARACTERES BÁSICOS NA FLASH)
// ============================================================================
static const uint8_t font5x7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // 0: ' '
    {0x3E,0x51,0x49,0x45,0x3E}, // 1: '0'
    {0x00,0x42,0x7F,0x40,0x00}, // 2: '1'
    {0x42,0x61,0x51,0x49,0x46}, // 3: '2'
    {0x21,0x41,0x45,0x4B,0x31}, // 4: '3'
    {0x18,0x14,0x12,0x7F,0x10}, // 5: '4'
    {0x27,0x45,0x45,0x45,0x39}, // 6: '5'
    {0x3C,0x4A,0x49,0x49,0x30}, // 7: '6'
    {0x01,0x71,0x09,0x05,0x03}, // 8: '7'
    {0x36,0x49,0x49,0x49,0x36}, // 9: '8'
    {0x06,0x49,0x49,0x29,0x1E}, // 10: '9'
    {0x00,0x60,0x60,0x00,0x00}, // 11: '.'
    {0x00,0x36,0x36,0x00,0x00}, // 12: ':'
    {0x1F,0x20,0x40,0x20,0x1F}, // 13: 'V'
    {0x7E,0x11,0x11,0x11,0x7E}, // 14: 'A'
    {0x7F,0x09,0x09,0x09,0x06}, // 15: 'P'
    {0x7F,0x08,0x08,0x08,0x7F}, // 16: 'H' (para mAh ou header)
    {0x7F,0x49,0x49,0x49,0x41}, // 17: 'E'
    {0x7F,0x09,0x19,0x29,0x46}, // 18: 'R'
    {0x46,0x49,0x49,0x49,0x31}, // 19: 'S'
    {0x3E,0x41,0x41,0x41,0x3E}, // 20: 'O'
    {0x01,0x01,0x7F,0x01,0x01}, // 21: 'T'
    {0x7F,0x40,0x40,0x40,0x40}, // 22: 'L'
    {0x00,0x41,0x7F,0x41,0x00}, // 23: 'I'
    {0x7F,0x09,0x09,0x01,0x01}, // 24: 'F'
};

static uint8_t char_to_idx(char c) {
    if (c >= '0' && c <= '9') return (c - '0') + 1;
    switch (c) {
        case '.': return 11; case ':': return 12; case 'V': return 13;
        case 'A': return 14; case 'P': return 15; case 'H': return 16;
        case 'E': return 17; case 'R': return 18; case 'S': return 19;
        case 'O': return 20; case 'T': return 21; case 'L': return 22;
        case 'I': return 23; case 'F': return 24; default:  return 0;
    }
}

// ============================================================================
// DRIVER I2C POR HARDWARE (PC1 = SDA, PC2 = SCL)
// ============================================================================
void i2c_init_hw(void) {
    RCC->APB2PCENR |= RCC_APB2Periph_GPIOC;
    RCC->APB1PCENR |= RCC_APB1Periph_I2C1;

    // PC1 e PC2 como Saída Alternada Open-Drain (50 MHz)
    GPIOC->CFGLR &= ~((0xF << (1 * 4)) | (0xF << (2 * 4)));
    GPIOC->CFGLR |=  ((GPIO_Speed_50MHz | GPIO_CNF_OUT_OD_AF) << (1 * 4)) |
                     ((GPIO_Speed_50MHz | GPIO_CNF_OUT_OD_AF) << (2 * 4));

    I2C1->CTLR1 |= I2C_CTLR1_SWRST;
    I2C1->CTLR1 &= ~I2C_CTLR1_SWRST;

    // Clock periférico = 24 MHz (HSI/2) ou 48 MHz -> configura I2C para ~400 kHz
    I2C1->CTLR2 = 24;
    I2C1->CKCFGR = I2C_CKCFGR_FS | 20; // Fast mode (~400 kHz)
    I2C1->CTLR1 |= I2C_CTLR1_PE;
}

void i2c_write_bytes(uint8_t control, const uint8_t *data, uint16_t len) {
    while (I2C1->STAR2 & I2C_STAR2_BUSY);
    I2C1->CTLR1 |= I2C_CTLR1_START;
    while (!(I2C1->STAR1 & I2C_STAR1_SB));

    I2C1->DATAR = (OLED_ADDR << 1);
    while (!(I2C1->STAR1 & I2C_STAR1_ADDR));
    (void)I2C1->STAR2;

    I2C1->DATAR = control;
    while (!(I2C1->STAR1 & I2C_STAR1_TXE));

    for (uint16_t i = 0; i < len; i++) {
        I2C1->DATAR = data[i];
        while (!(I2C1->STAR1 & I2C_STAR1_TXE));
    }
    while (!(I2C1->STAR1 & I2C_STAR1_BTF));
    I2C1->CTLR1 |= I2C_CTLR1_STOP;
}

// ============================================================================
// DRIVER OLED SSD1306 (SEM FRAMEBUFFER EM RAM)
// ============================================================================
void oled_cmd(uint8_t cmd) {
    i2c_write_bytes(0x00, &cmd, 1);
}

void oled_init(void) {
    Delay_Ms(50);
    const uint8_t init_seq[] = {
        0xAE,       // Display OFF
        0x20, 0x02, // Page Addressing Mode
        0x8D, 0x14, // Charge Pump ON
        0xA1,       // Segment Re-map
        0xC8,       // COM Output Scan Direction
        0xDA, 0x12, // COM Pins (128x64)
        0x81, 0xCF, // Contraste
        0xAF        // Display ON
    };
    for (uint8_t i = 0; i < sizeof(init_seq); i++) {
        oled_cmd(init_seq[i]);
    }
}

void oled_set_cursor(uint8_t page, uint8_t col) {
    oled_cmd(0xB0 + page);
    oled_cmd(0x00 + (col & 0x0F));
    oled_cmd(0x10 + ((col >> 4) & 0x0F));
}

void oled_clear(void) {
    uint8_t zeros[16] = {0};
    for (uint8_t p = 0; p < 8; p++) {
        oled_set_cursor(p, 0);
        for (uint8_t c = 0; c < 8; c++) {
            i2c_write_bytes(0x40, zeros, 16);
        }
    }
}

// Desenha texto em tamanho 2x (altura 16 pixels = 2 páginas) para leitura fácil na bancada
void oled_print_2x(uint8_t page, uint8_t col, const char *str) {
    while (*str) {
        uint8_t idx = char_to_idx(*str++);
        uint8_t top[12] = {0};
        uint8_t bot[12] = {0};

        for (uint8_t i = 0; i < 5; i++) {
            uint8_t line = font5x7[idx][i];
            uint8_t t = 0, b = 0;
            for (uint8_t bit = 0; bit < 4; bit++) {
                if (line & (1 << bit))       t |= (3 << (bit * 2));
                if (line & (1 << (bit + 4))) b |= (3 << (bit * 2));
            }
            top[i * 2] = t; top[i * 2 + 1] = t;
            bot[i * 2] = b; bot[i * 2 + 1] = b;
        }
        oled_set_cursor(page, col);
        i2c_write_bytes(0x40, top, 12);
        oled_set_cursor(page + 1, col);
        i2c_write_bytes(0x40, bot, 12);
        col += 12;
    }
}

// ============================================================================
// ADC POR HARDWARE (PD4 = AIN7 Corrente, PD5 = AIN5 Tensão)
// ============================================================================
void adc_init_hw(void) {
    RCC->APB2PCENR |= RCC_APB2Periph_GPIOD | RCC_APB2Periph_ADC1;

    // PD4 e PD5 como Entrada Analógica (CNF = 00, MODE = 00)
    GPIOD->CFGLR &= ~((0xF << (4 * 4)) | (0xF << (5 * 4)));

    // Clock ADC = PCLK2 / 8
    RCC->CFGR0 |= RCC_ADCPRE_DIV8;

    ADC1->CTLR2 |= ADC_ADON;
    Delay_Ms(1);

    // Calibração interna do ADC
    ADC1->CTLR2 |= ADC_RSTCAL;
    while (ADC1->CTLR2 & ADC_RSTCAL);
    ADC1->CTLR2 |= ADC_CAL;
    while (ADC1->CTLR2 & ADC_CAL);
}

uint16_t adc_read_avg(uint8_t channel) {
    // Tempo de amostragem máximo (241.5 ciclos) para estabilidade total com 100nF
    ADC1->SAMPTR2 = (0x7 << (channel * 3));
    ADC1->RSQR3 = channel;

    uint32_t sum = 0;
    for (uint8_t i = 0; i < 32; i++) {
        ADC1->CTLR2 |= ADC_SWSTART;
        while (!(ADC1->STATR & ADC_EOC));
        sum += ADC1->RDATAR;
    }
    return (uint16_t)(sum >> 5); // Média de 32 amostras
}

// Formata número inteiro em milivolts/miliamperes como "X.XX" (ex: 6620 -> "6.62")
void format_val(uint32_t milli, char *buf, char unit) {
    uint32_t inteiro = milli / 1000;
    uint32_t dec = (milli % 1000) / 10;
    buf[0] = (inteiro >= 10) ? ('0' + (inteiro / 10)) : ' ';
    buf[1] = '0' + (inteiro % 10);
    buf[2] = '.';
    buf[3] = '0' + (dec / 10);
    buf[4] = '0' + (dec % 10);
    buf[5] = unit;
    buf[6] = '\0';
}

// ============================================================================
// LOOP PRINCIPAL
// ============================================================================
int main(void) {
    SystemInit();
    i2c_init_hw();
    adc_init_hw();
    oled_init();
    oled_clear();

    oled_print_2x(0, 0, "LIFE TESTE");

    uint32_t pico_ma = 0;
    char str_buf[12];

    while (1) {
        // 1. Lê canais ADC (CH7 = PD4 Corrente, CH5 = PD5 Tensão)
        uint32_t raw_i = adc_read_avg(7);
        uint32_t raw_v = adc_read_avg(5);

        // 2. Converte ADC (0..1023) para mV no pino
        uint32_t pin_mv_i = (raw_i * VREF_MV) >> 10;
        uint32_t pin_mv_v = (raw_v * VREF_MV) >> 10;

        // 3. Aplica fatores do divisor e do ganho do shunt
        uint32_t corr_ma = (pin_mv_i * I_CAL_NUM) / I_CAL_DEN;
        uint32_t tens_mv = (pin_mv_v * V_DIV_NUM) / V_DIV_DEN;

        if (corr_ma > pico_ma) {
            pico_ma = corr_ma;
        }

        // 4. Atualiza OLED:
        // Linha 2: Tensão atual (ex: "V: 6.62V")
        oled_print_2x(2, 0, "V:");
        format_val(tens_mv, str_buf, 'V');
        oled_print_2x(2, 24, str_buf);

        // Linha 4: Corrente atual (ex: "I: 1.47A")
        oled_print_2x(4, 0, "I:");
        format_val(corr_ma, str_buf, 'A');
        oled_print_2x(4, 24, str_buf);

        // Linha 6: Pico máximo registrado (ex: "P: 2.10A")
        oled_print_2x(6, 0, "P:");
        format_val(pico_ma, str_buf, 'A');
        oled_print_2x(6, 24, str_buf);

        Delay_Ms(100); // Atualiza 10x por segundo
    }
}