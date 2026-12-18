// myboard.h

// setting first overrides the value in the default header
/* 
Let's support generic Flash memory so to keep the code compatible with 
all Pico clones, we need to set the following define to 1
*/
//#define PICO_BOOT_STAGE2_CHOOSE_GENERIC_03H 1   // generic: 03h read, rated ~50MHz on Winbond
/*
Winbond W25Qxx: quad fast read (EBh), rated to 133MHz. With CLKDIV 2 at 238MHz
the flash runs at ~119MHz, inside that rating, and XIP cache misses refill about
4x faster than with 03h. Boards with non-Winbond flash may need the generic
03h setting above (and a higher CLKDIV) instead.
*/
#define PICO_BOOT_STAGE2_CHOOSE_W25Q080 1

#define PICO_FLASH_SPI_CLKDIV 2     // use for winbond flash and most flash
//#define PICO_FLASH_SPI_CLKDIV 4     // use for slower flash (e.g. zbit)

// pick up the rest of the settings
#include "boards/pico.h"
