# Исходный код

Прошивки написаны на C для ATmega328P. В каждой папке файл .ino открывает проект в Arduino IDE, а выполнение начинается с функции main в main.c.

| Файл | Назначение |
|---|---|
| [OpticalTX/main.c](OpticalTX/main.c) | Ввод по UART, формирование кадров, управление D8 |
| [OpticalRX/main.c](OpticalRX/main.c) | АЦП, синхронизация, сборка блоков |
| [OpticalRX/lcd.c](OpticalRX/lcd.c) | I²C, транслитерация и прокрутка |
| [Кодер](OpticalTX/hamming.h) и [декодер](OpticalRX/hamming.h) | Расширенный код Хэмминга |
| [board.h](OpticalTX/board.h) и [crc.h](OpticalTX/crc.h) | Настройки AVR и контрольная сумма. Копии в двух каталогах сверяются при сборке |

[Сборка и запуск](../README.md#сборка) · [Архитектура](../docs/documentation.md#архитектура)
