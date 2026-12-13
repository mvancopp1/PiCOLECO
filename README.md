# PiCOLECO
Colecovision flash multicart based on Pico clone

This repository and code version is forked from aotta/PiCOLECO here on GitHub. Aotta deserves much credit and thanks for developing this product and I hope this branch will enhance everyone's enjoyment of it use!

To help identify this code over other PiColeco operating code the version number will end in "M" and will appear on the Configuration screen within the menu.

PiCOLECO is a multicart DIY yourself based on cheap "purple" Raspberry Pi Pico clone.
It should work for all known Colecovision ROM types:
  - Standard 32k
  - Activision 64k carts: Boxxle, Jewel Panic, The Black Onyx,
  - MegaCart: 128k, 256k, 512k, 1MB, 2MB, and 4MB are all supported (v3.22M and above).

**WARNING!** "purple" Pico has not the same pinout of original Raspberry "green" ones, you MUST use the clone or you may damage your hardware. **You must use the 16MByte** version of the Purple Pico (the small 8 pin chip will be label "25Q128". The "25Q32" is a 4Mbyte version and will not work properly once you start adding files.

**NOTE** FAT FS used for flash file management is quite simple, you can't use FILENAME LONGER THAN 32 BYTES INCLUDED SUFFIX!!!!! 
PLEASE RENAME YOUR BIN FILES OR THE GAMES WON'T START AT ALL!!!

![ScreenShot](https://raw.githubusercontent.com/aotta/PiCOLECO/main/Pictures/picocv1.jpg)
![ScreenShot](https://raw.githubusercontent.com/aotta/PiCOLECO/main/Pictures/picocv2.jpg)

Kicad project and gerbers files for the pcb are in the PCB folder, you need only a diode and a push buttons for resetting the cart if needed or want restart. 
Add you pico clone, and flash the firmware ".uf2" in the Pico by connecting it while pressing button on Pico and drop it in the opened windows on PC.
After flashed with firmware, and every time you have to change your ROMS repository, you can simply connect the Pico to PC and drag&drop "BIN" files  into.

More info on AtariAge forum: https://forums.atariage.com/topic/366660-picoleco-a-diy-multicart-for-colecovision/


Even if the diode should protect your console, **DO NOT CONNECT PICO WHILE INSERTED IN A POWERED ON CONSOLE!**


## Credits
Thank to Robin Robin Edwards and his A8PicoCart (https://github.com/robinhedwards/A8PicoCart), i found very smart his way to manage the Flash RAM and the USB updates, so i admit i took large parte of his code for it!.
I used also the new and fantastic CVBasic for writing menu and file selector in Colecovision, thank to Oscar Toledo (https://nanochess.org/) for creating it.



![ScreenShot](https://raw.githubusercontent.com/aotta//PiCOLECO/main/Pictures/picocv3.jpg)
![ScreenShot](https://raw.githubusercontent.com/aotta//PiCOLECO/main/Pictures/picocv4.jpg)
