FLAGS = -mmcu=atmega328p -DF_CPU=16000000UL -std=gnu11 -Os -Wall -Wextra
all: check-headers tx.hex rx.hex
tx.elf: OpticalTX/crc.h OpticalTX/hamming.h OpticalTX/main.c OpticalTX/board.h
	avr-gcc $(FLAGS) OpticalTX/main.c -o $@
rx.elf: OpticalRX/crc.h OpticalRX/hamming.h OpticalRX/main.c OpticalRX/board.h OpticalRX/lcd.c OpticalRX/lcd.h
	avr-gcc $(FLAGS) OpticalRX/main.c OpticalRX/lcd.c -o $@
%.hex: %.elf
	avr-objcopy -O ihex -R .eeprom $< $@
	avr-size $<

.PHONY: all clean check-headers
check-headers:
	cmp OpticalTX/board.h OpticalRX/board.h
	cmp OpticalTX/crc.h OpticalRX/crc.h

clean:
	$(RM) tx.hex rx.hex tx.elf rx.elf
