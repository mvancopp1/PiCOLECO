/*
 * activision_eeprom.h -- I2C EEPROM emulation (24C08 / 24C256) public API.
 * Implemented in activision_eeprom.c. Single core: ee_init() and ee_update()
 * must all run on the same core as the bus loop (or with that core parked).
 */
#ifndef ACTIVISION_EEPROM_H
#define ACTIVISION_EEPROM_H

#include <stdint.h>

typedef enum { EE_24C08 = 0, EE_24C256 = 1 } eeprom_type_t;

/*
 * Select the chip and start with a blank (0xFF) EEPROM. 
 `cs` is the A2:A0 chip-select value (24C256 only;
 * ignored for 24C08). May be called again to switch type, but not while
 * ee_update() is running.
 */
void ee_init(eeprom_type_t type, uint8_t cs);

/*
 * Feed the line levels the Z80 drives (each exactly 0 or 1; 1 = released).
 * Call once for every change of SCL or SDA, in order.
 */
void ee_update(uint32_t scl, uint32_t sda);

/*
 * Level the EEPROM itself drives on SDA: 0 = pulling the line low, 1 =
 * released. The level on the wire is (Z80's SDA level) & eeprom_sda_out.
 */
extern uint32_t eeprom_sda_out;

#endif
