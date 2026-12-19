FLAGS = -mmcu=atmega328p -DF_CPU=16000000UL -std=gnu11 -Os -Wall -Wextra
all: check-headers tx.hex rx.hex
tx.elf: OpticalTX/hamming.h OpticalTX/main.c OpticalTX/board.h
	avr-gcc $(FLAGS) OpticalTX/main.c -o $@
rx.elf: OpticalRX/hamming.h OpticalRX/main.c OpticalRX/board.h
	avr-gcc $(FLAGS) OpticalRX/main.c -o $@
%.hex: %.elf
	avr-objcopy -O ihex -R .eeprom $< $@
	avr-size $<

.PHONY: all clean check-headers
check-headers:
	cmp OpticalTX/board.h OpticalRX/board.h

clean:
	$(RM) tx.hex rx.hex tx.elf rx.elf
