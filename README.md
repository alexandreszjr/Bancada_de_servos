# Bancada de Ensaio de Servos (LiFe 2S) — CH32V003F4P6

Firmware em C puro (`ch32v003fun`) para leitura de tensão, corrente e potência de até 10 servos analógicos com exibição em display OLED I2C (SSD1306).

## Pinagem (TSSOP-20)
- `PD4`: Leitura de corrente (`A_LIFE` — saída do LM358, ganho ~10,22x sobre shunt de 0,1 Ω)
- `PD5`: Leitura de tensão (`V_LIFE` — divisor resistivo 6k8 / 5k1)
- `PC1` / `PC2`: Barramento I2C (`SDA` / `SCL`) para OLED 0x3C
- `PD7`: Pino de Reset (capacitor de 100 nF para GND)
- `PD1`: Interface de gravação `SWIO` (WCH-LinkE)

## Procedimento de Calibração (`src/main.c`)
1. **`VREF_MV` (linha 8):** Medir tensão real na saída `3V3` do AMS1117 em mV (ex: `3280` para `3,28 V`).
2. **`V_DIV_NUM` (linha 12):** `Valor_Atual * (V_Multimetro / V_Display)`.
3. **`I_CAL_DEN` (linha 18):** `Valor_Atual * (I_Display / I_Multimetro)` com multímetro em série na escala de `10 A` entre o barramento `GND` dos servos e o shunt.
