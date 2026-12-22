FLAGS = -mmcu=atmega328p -DF_CPU=16000000UL -std=gnu11 -Os -Wall -Wextra
all: check-headers tx.hex rx.hex
tx.elf: src/OpticalTX/crc.h src/OpticalTX/hamming.h src/OpticalTX/main.c src/OpticalTX/board.h
	avr-gcc $(FLAGS) src/OpticalTX/main.c -o $@
rx.elf: src/OpticalRX/crc.h src/OpticalRX/hamming.h src/OpticalRX/main.c src/OpticalRX/board.h src/OpticalRX/lcd.c src/OpticalRX/lcd.h
	avr-gcc $(FLAGS) src/OpticalRX/main.c src/OpticalRX/lcd.c -o $@
%.hex: %.elf
	avr-objcopy -O ihex -R .eeprom $< $@
	avr-size $<

.PHONY: all clean check-headers
check-headers:
	cmp src/OpticalTX/board.h src/OpticalRX/board.h
	cmp src/OpticalTX/crc.h src/OpticalRX/crc.h

clean:
	$(RM) tx.hex rx.hex tx.elf rx.elf
