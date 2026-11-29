/*
//                       PiCOLECO MultiCART by Andrea Ottaviani 2024
//
//  COLECOVISION  multicart based on Raspberry Pico board -
//
//  More info on https://github.com/aotta/ 
//
//   parts of code are directly from the A8PicoCart project by Robin Edwards 2023
//  
//   Needs to be a release NOT debug build for the cartridge emulation to work
// 
//   Edit myboard.h depending on the type of flash memory on the pico clone//
//
//   v. 1.0 2024-05-15 : Initial version for Pi Pico 
//
*/



#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"
#include "pico/time.h"
#include "tusb.h"

#include "coleco_cart.h"
#include "fatfs_disk.h"
#include "hardware/vreg.h"
#include "hardware/clocks.h"
#include "pico/multicore.h"


//void cdc_task(void);


//--------------------------------------------------------------------+
// USB CDC
//--------------------------------------------------------------------+
void cdc_task(void)
{
  // connected() check for DTR bit
  // Most but not all terminal client set this when making connection
  // if ( tud_cdc_connected() )
  {
    // connected and there are data available
    if ( tud_cdc_available() )
    {
      // read data
      char buf[64];
      uint32_t count = tud_cdc_read(buf, sizeof(buf));
      (void) count;

      // Echo back
      // Note: Skip echo by commenting out write() and write_flush()
      // for throughput test e.g
      //    $ dd if=/dev/zero of=/dev/ttyACM0 count=10000
      tud_cdc_write(buf, count);
      tud_cdc_write_flush();
    }
  }
}

// Invoked when cdc when line state changed e.g connected/disconnected
void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts)
{
  (void) itf;
  (void) rts;

  // TODO set some indicator
  if ( dtr )
  {
    // Terminal connected
  }else
  {
    // Terminal disconnected
  }
}

// Invoked when CDC interface received data from host
void tud_cdc_rx_cb(uint8_t itf)
{
  (void) itf;
}


int main(void)
{
  // Make sure the second CPU is not running the Cart/memory loop.
  //multicore_reset_core1();
  // overclocking isn't necessary for most functions - but XEGS carts weren't working without it
	// I guess we might as well have it on all the time.
  /*
  If we overclock the CPU above 225mhz we should increase the voltage slightly.
  We don't need much of an overclock when running from RAM but we are now
  running the cart straight from flash, which much slower. We need more overclock
  to compensate for this speed loss.
  225Mhz runs all carts tested 100% stable, with voltage increase.
  */
  vreg_set_voltage(VREG_VOLTAGE_1_20);
  sleep_ms(10);
	set_sys_clock_khz(230000, true);
  sleep_ms(10);
      
  stdio_init_all();   // for serial output, via printf()
  gpio_init_mask(0x0FFF7FFF);
  gpio_set_dir_in_masked(0x0FFF7FFF);
 
  while(1) {          
    while (to_ms_since_boot(get_absolute_time()) < 300) {
      if ((gpio_get_all()&0x0FFF7FFF))
        coleco_cart_main();
    }

    tusb_init();
    tud_init(BOARD_TUD_RHPORT);
     
    while (1) {
      tud_task(); // tinyusb device task
      cdc_task();
    }
  }
  return 0;
}

//--------------------------------------------------------------------+
// Device callbacks
//--------------------------------------------------------------------+

// Invoked when device is mounted
void tud_mount_cb(void)
{
  printf("Device mounted\n"); 
  if (!mount_fatfs_disk())
    create_fatfs_disk();
}

// Invoked when device is unmounted
void tud_umount_cb(void)
{
  printf("Device unmounted\n");  
}

// Invoked when usb bus is suspended
// remote_wakeup_en : if host allow us  to perform remote wakeup
// Within 7ms, device must draw an average of current less than 2.5 mA from bus
void tud_suspend_cb(bool remote_wakeup_en)
{
  (void) remote_wakeup_en;
//  blink_interval_ms = BLINK_SUSPENDED;
}

// Invoked when usb bus is resumed
void tud_resume_cb(void)
{
//  blink_interval_ms = BLINK_MOUNTED;
}
