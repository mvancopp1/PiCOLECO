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
//   v. 1.0c 2025-11-05: fix bug pacman compilation-porting to sdk 2.2
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pico/multicore.h"
#include "hardware/gpio.h"
#include "pico/platform.h"
#include "pico/stdlib.h"
#include "hardware/vreg.h"
#include "hardware/clocks.h"
#include "pico/divider.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/structs/timer.h"
#include "coleco_cart.h"

#include "tusb.h"
#include "ff.h"
#include "fatfs_disk.h"
#include "ctype.h"

#ifndef pencil
#include "rom.h"
#include "waitforreset.h"
#else
#include "rom_pencil.h"
#include "waitforreset_pencil.h"
#endif
#include "savingmsgscreen.h"
#include "activision_eeprom.h"

// Pico pin usage definitions
#define A0_PIN 0
#define A1_PIN 1
#define A2_PIN 2
#define A3_PIN 3
#define A4_PIN 4
#define A5_PIN 5
#define A6_PIN 6
#define A7_PIN 7
#define A8_PIN 8
#define A9_PIN 9
#define A10_PIN 10
#define A11_PIN 11
#define A12_PIN 12
#define A13_PIN 13
#define A14_PIN 14
#define A15_PIN 15 // non collegato
#define D0_PIN 16
#define D1_PIN 17
#define D2_PIN 18
#define D3_PIN 19
#define D4_PIN 20
#define D5_PIN 21
#define D6_PIN 22
#define D7_PIN 23
#define FCE0_PIN 24
#define FCE1_PIN 25
#define FCE2_PIN 26
#define FCE3_PIN 27

// Pico pin usage masks

#define A0_PIN_MASK 0x00000001L //gpio 0
#define A1_PIN_MASK 0x00000002L
#define A2_PIN_MASK 0x00000004L
#define A3_PIN_MASK 0x00000008L
#define A4_PIN_MASK 0x00000010L
#define A5_PIN_MASK 0x00000020L
#define A6_PIN_MASK 0x00000040L
#define A7_PIN_MASK 0x00000080L
#define A8_PIN_MASK 0x00000100L
#define A9_PIN_MASK 0x00000200L
#define A10_PIN_MASK 0x00000400L
#define A11_PIN_MASK 0x00000800L
#define A12_PIN_MASK 0x00001000L
#define A13_PIN_MASK 0x00002000L
#define A14_PIN_MASK 0x00004000L //gpio 14
#define A15_PIN_MASK 0x00008000L // NON COLLEGETO
#define D0_PIN_MASK 0x00010000L  //gpio 16
#define D1_PIN_MASK 0x00020000L
#define D2_PIN_MASK 0x00040000L
#define D3_PIN_MASK 0x00080000L
#define D4_PIN_MASK 0x00100000L
#define D5_PIN_MASK 0x00200000L // gpio 21
#define D6_PIN_MASK 0x00400000L
#define D7_PIN_MASK 0x00800000L
#define D0_PIN_NUMBER 16
#define D1_PIN_NUMBER 17
#define D2_PIN_NUMBER 18
#define D3_PIN_NUMBER 19
#define D4_PIN_NUMBER 20
#define D5_PIN_NUMBER 21
#define D6_PIN_NUMBER 22
#define D7_PIN_NUMBER 23

#define FCE0_PIN_MASK 0x01000000L //gpio 24 enable $8000
#define FCE1_PIN_MASK 0x02000000L //gpio 25 enable $a000
#define FCE2_PIN_MASK 0x04000000L //gpio 26 enable $c000
#define FCE3_PIN_MASK 0x08000000L //gpio 27 enable $e000

// Aggregate Pico pin usage masks
#define ALL_GPIO_MASK 0x0FFF7FFFL
#define BUS_PIN_MASK 0x00007FFFL
#define DATA_PIN_MASK 0x00FF0000L
#define FLAG_MASK 0x0F000000L
#define ALWAYS_IN_MASK (BUS_PIN_MASK | FLAG_MASK)
#define ALWAYS_OUT_MASK (DATA_PIN_MASK)

#define SET_DATA_MODE_OUT gpio_set_dir_out_masked(DATA_PIN_MASK)
#define SET_DATA_MODE_IN gpio_set_dir_in_masked(DATA_PIN_MASK)

typedef struct {
	uint16_t cart_size;
	char cart_info[1024];
	/*
	Big enough for Boxxle, 256 for other activisiom carts,
	and 2k for Lords of Dungeons
	*/
	char ram[32 * 1024] __attribute__((aligned(4)));
} save_data_t;

save_data_t __uninitialized_ram(save_data);

/*
RAM copies of the special carts served while a game loads (cart_type < 0).
The originals are const arrays in flash. Core1 must never read flash while
core0 erases or programs it (XIP is unavailable then), so core1 serves these
copies instead. Filled in coleco_cart_main() before core1 is first started.
*/
static uint8_t waitforreset_ram[sizeof(_acwaitforreset)] __attribute__((aligned(4)));
static uint8_t savingmsg_ram[sizeof(_acsavingmsgscreen)] __attribute__((aligned(4)));
/*
core1 gets its own stack in main RAM. Its default stack (SCRATCH_X, 0x20040800-0x20041000)
sits directly below core0's stack, so a deep core0 call (FatFs + flash writes) overwrote
core1's saved pointers and core1 then served garbage ("insert cartridge") or hung.
With core1 moved here, core0 can use all of SCRATCH_X and SCRATCH_Y (8 KB) safely.
*/
static uint32_t core1_stack[512] __attribute__((aligned(8))); // 2 KB

char rb_lo, rb_hi;
// Pico -> menu mailbox. Offsets from $8000, placed at $A000+ so it can never
// overwrite the 8K menu ROM. splash.bas must use the same addresses.
#define MB_STATUS 0x2000 // $A000
#define MB_NAMES 0x2003  // $A003, 20 x 32 bytes
#define MB_ISDIR 0x2400  // $A400, 20 bytes

#define BINLENGTH 1024 * 64 + 1
unsigned char rom_buffer[BINLENGTH] __attribute__((aligned(4)));
unsigned char file_table[256 * 100] = {0};
unsigned char file_names[32 * 25] = {0};
char cur_path[256] = "";
char path[256];
int page_first = 0, page_end = 0;
volatile char cmd = 0;
char error_buf[40];
bool cmd_executing;
int detected_cart_type = 0;
int rom_size;
int last_pos;
volatile bool cart_loading = false;
volatile int pending_cart_type = 0;
volatile int cart_type = 0;
volatile bool cart_loop_started = false;
volatile uint32_t core1_live_count = 0;
BYTE file_header[200];
char auto_save_header[] = "This cart needs a file save:::";
uint32_t sector_map[((4 * (1024 * 1024)) / 512)] __attribute__((aligned(4)));

FRESULT write_config_values(const char *filename);

struct config_data {
	bool skip_splash;
	bool remember_last_cart;
	bool skip_cart_data_save;
	char last_cart[255];
};
struct config_data config = {false, false, false, ""};

// Activision cart EEPROM emulation
#define EEPROM_INLINE static inline __attribute__((always_inline))
#define EEPROM_MAX_SIZE 32768u

enum { M_IDLE, M_RX, M_ACK_PRE, M_ACK_HOLD, M_TX, M_ACK_IN };
enum { W_DEV, W_AHI, W_ALO, W_DATA, W_READ };

typedef struct {
	/* hot fields first */
	uint32_t scl, sda; /* last master levels (0/1)                 */
	uint32_t mode;
	uint32_t what;  /* meaning of the byte being received       */
	uint32_t sh;    /* RX shift with sentinel (starts at 1)     */
	uint32_t txreg; /* TX shift: (byte<<1)|1, sentinel at bit 0 */
	uint32_t acked;
	uint32_t addr;
	uint32_t addr_hi;
	uint32_t dev_hi;   /* 24C08: A9:A8 from device byte, pre-shifted<<8 */
	uint32_t amask;    /* size-1                                   */
	uint32_t pmask;    /* page-1                                   */
	uint32_t two_byte; /* 1 = 24C256 style addressing              */
	uint32_t cs;
} eeprom_t;

static eeprom_t eeprom;

uint32_t eeprom_sda_out = 1u; /* 0 = EEPROM pulls SDA low (see header)    */

// Directory listing
typedef struct {
	char is_dir;
	char filename[13];
	char long_filename[32];
	char full_path[210];
} dir_entry_t; // 256 bytes = 256 entries in 64k

int num_dir_entries = 0; // how many entries in the current directory

FILINFO fno;
char search_fname[FF_LFN_BUF + 1];

////////////////////////////////////////////////////////////////////////////////////
//                     Error(N)
////////////////////////////////////////////////////////////////////////////////////
void error(int blink_count) {

	gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
	while (1) {

		for (int i = 0; i < blink_count; i++) {
			gpio_put(PICO_DEFAULT_LED_PIN, true);
			sleep_ms(600);
			gpio_put(PICO_DEFAULT_LED_PIN, false);
			sleep_ms(500);
		}
		sleep_ms(2000);
	}
}

#pragma GCC push_options

/*
////////////////////////////////////////////////////////////////////////////////////
//                     Start-up delay stub (Adam CV reset fix)
////////////////////////////////////////////////////////////////////////////////////
Some SGM games (Ghost, Children of the Night) black-screen on the Adam when they
start right after a CV reset: the hardware is not ready for their first SGM RAM
and AY checks. A real cartridge fails the same way. A 20 ms delay before the game
starts fixes it on the Adam. (40 ms was also tried for Ghost on a ColecoVision.)

The BIOS quick start ($55AA header) reads exactly $8000, $8001, $800A, $800B from
the cart and then jumps to the start address it read from $800A. Its own code is
in the console ROM, so no other cart reads happen in between; a running game cannot
make this sequence because its own opcode fetches come from the cart.

When core1 sees the sequence, the BIOS still gets the real start address. Core1
then serves this stub over the game's first 22 bytes, at the start address itself:

	start+0   di
	start+1   in   a,($BF)        ; clear a pending VDP interrupt
	start+3   ld   a,$82
	start+5   out  ($BF),a
	start+7   ld   a,$81
	start+9   out  ($BF),a        ; VDP reg 1 = $82: display off, NMI off
	start+11  ld   bc,$0AC1       ; 2753 x 26 T = about 20 ms
	start+14  dec  bc
	start+15  ld   a,b
	start+16  or   c
	start+17  jr   nz,start+14
	start+19  jp   start

Once the last byte of that jp has been served, the stub is switched off, so the
jump lands on the game's real code. While the stub runs, $8021/$8022 (the BIOS NMI
jumps there) read as RETN, in case an NMI arrives before the stub turns NMIs off.
The stub is only used when the start address is in $8024-$BFEA (after the header,
and the whole stub inside the fixed $8000-$BFFF area).

Timing: the serving loops put the ROM byte on the bus exactly as before, and only
then run the boot check, while they wait for the read cycle to end. Normal reads
are not slowed down. Only instruction fetches are ever replaced (the stub bytes and
the RETN), never data reads: the replacement is written over the data pins after
the ROM byte, well ahead of the Z80 latching an instruction fetch (about 700 ns
with the ColecoVision wait state).
*/
#define ROM_BYTE(a) (*((BYTE *)(sector_map[((a) >> 9)] + ((a) & 0x1ff))))
#define BOOT_STUB_LEN 22

static uint8_t boot_stub[BOOT_STUB_LEN] = {
	0xF3,             /* di */
	0xDB, 0xBF,       /* in a,($BF) */
	0x3E, 0x82,       /* ld a,$82 */
	0xD3, 0xBF,       /* out ($BF),a */
	0x3E, 0x81,       /* ld a,$81 */
	0xD3, 0xBF,       /* out ($BF),a */
	0x01, 0xC1, 0x0A, /* ld bc,$0AC1 (about 20 ms) */
	0x0B,             /* dec bc */
	0x78,             /* ld a,b */
	0xB1,             /* or c */
	0x20, 0xFB,       /* jr nz,dec bc */
	0xC3, 0x00, 0x00  /* jp start, patched in boot_hook_init() */
};

static volatile uint32_t boot_cache_sink; /* see boot_hook_init() */

typedef struct {
	uint32_t hs;      /* 0 idle, 1 saw $8000, 2 saw $8001, 3 saw $800A, 4 stub running */
	uint32_t start15; /* start address as a 15-bit cart address */
	bool enabled;
} boot_hook_t;

/*
fixed_offset: where the ROM's $8000 bank lives in the file (megacarts: last bank).
*/
static void __no_inline_not_in_flash_func(boot_hook_init)(boot_hook_t *h, uint32_t fixed_offset) {
	uint32_t start = ROM_BYTE(fixed_offset + 0x0A) | (ROM_BYTE(fixed_offset + 0x0B) << 8);
	h->hs = 0;
	h->start15 = start & 0x7FFF;
	h->enabled = (start >= 0x8024) && (start <= (0xC000 - BOOT_STUB_LEN));
	boot_stub[BOOT_STUB_LEN - 2] = start & 0xFF;
	boot_stub[BOOT_STUB_LEN - 1] = start >> 8;
	/*
	Warm the XIP flash cache with every ROM byte the boot path uses: the header and
	start address ($8000-$800B), the NMI vector ($8021-$8022) and the bytes at the
	start address that the stub is served over. After a menu load or autostart the
	cache holds FatFs data (a flash write empties it completely), so these reads
	would miss; a miss plus the boot check can then put a stub byte on the bus too
	late. A CV reset during a running game always worked because they were cached.
	This runs as core1 switches to the game, about 1 ms before the BIOS reads $8000.
	*/
	uint32_t sum = 0;
	for (uint32_t i = 0; i < 0x0C; i++)
		sum += ROM_BYTE(fixed_offset + i);
	sum += ROM_BYTE(fixed_offset + 0x21) + ROM_BYTE(fixed_offset + 0x22);
	if (h->enabled) {
		for (uint32_t i = 0; i < BOOT_STUB_LEN; i++)
			sum += ROM_BYTE(fixed_offset + h->start15 + i);
	}
	boot_cache_sink = sum; /* volatile store: keeps the compiler from dropping the reads */
}

/*
Called after the ROM byte is on the bus, for cart reads in the $8000-$BFFF area
when h->hs != 0 or a < 0x0C. a is the 15-bit cart address before any bank offset.
Returns the byte to put on the bus instead, or -1 to leave the ROM byte.
*/
static __force_inline int boot_hook(uint32_t a, boot_hook_t *h) {
	uint32_t hs = h->hs;
	if (hs == 4) {
		uint32_t i = a - h->start15;
		if (i < BOOT_STUB_LEN) {
			if (i == (BOOT_STUB_LEN - 1))
				h->hs = 0; /* last byte of "jp start": the game takes over */
			return boot_stub[i];
		}
		if (a == 0x0021)
			return 0xED; /* RETN, for an NMI before the stub turns NMIs off */
		if (a == 0x0022)
			return 0x45;
		if (a == 0x0000)
			h->hs = 1; /* the BIOS is starting again */
		return -1;
	}
	if (a == 0x0000)
		hs = 1; /* header read: maybe the BIOS starting the cart */
	else if ((hs == 1) && (a == 0x0001))
		hs = 2;
	else if ((hs == 2) && (a == 0x000A))
		hs = 3;
	else if ((hs == 3) && (a == 0x000B))
		hs = h->enabled ? 4 : 0; /* the BIOS now jumps to start: serve the stub there */
	else
		hs = 0;
	h->hs = hs;
	return -1;
}

__attribute__((optimize("O3"))) void __not_in_flash_func(run_mega_cart()) {
	/*
	The upper, switchable bank, must default to 1 for Donkey Kong 3 to work.
	Other carts do not seem to depend on a default.
	*/
	uint32_t bank = 1;
	uint32_t rom_bank_mask = 0;
	uint32_t rom_offset = 0;
	uint32_t addr_offset = 0x00000000;
	uint32_t pins;
	uint32_t addr;
	uint32_t hot_spot_addr = 0x7fc0; 

	switch (cart_type) {
		case (4):
			rom_bank_mask = 3;
			break;
		case (5):
			rom_bank_mask = 7;
			break;
		case (6):
			rom_bank_mask = 15;
			break;
		case (7):
			rom_bank_mask = 31;
			break;
		case (8):
			rom_bank_mask = 63;
			break;
		case (9):
			rom_bank_mask = 127;
			hot_spot_addr = 0x7f00;
			break;
		case (10):
			rom_bank_mask = 255;
			hot_spot_addr = 0x7f00;
			break;
	}
	
	rom_offset = (rom_bank_mask * 0x4000);
	boot_hook_t bh;
	boot_hook_init(&bh, rom_offset);
	while (cart_type > 0) {
		pins = gpio_get_all();
		addr = (pins & BUS_PIN_MASK);
		if ((pins & FLAG_MASK) != 0x0f000000) {
			if (addr < 0x4000) {
				addr += rom_offset;
				SET_DATA_MODE_OUT;
				gpio_put_masked(DATA_PIN_MASK, *((BYTE *)(sector_map[(addr >> 9)] + (addr & 0x1ff)))
				                                   << 16);
				/* boot check after the byte is out, so normal reads are not delayed */
				if ((bh.hs != 0) || ((pins & BUS_PIN_MASK) < 0x0C)) {
					int r = boot_hook(pins & BUS_PIN_MASK, &bh);
					if (r >= 0)
						gpio_put_masked(DATA_PIN_MASK, (uint32_t)r << 16);
				}
				/*
				Wait for the cycle to complete before relasing the data. If we
				release it to soon the data is intermittantly missed. This caused 
				many cartridges to be flaky. We don't need more CPU sppeed, just 
				the waiting works fine.
				*/
				while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
				}
				SET_DATA_MODE_IN;
			} else {
				if (addr >= hot_spot_addr) {
					bank = ((addr & rom_bank_mask));
					addr_offset = (uint32_t)((uint32_t)(bank - 1) * (uint32_t)0x4000);
				} else {
					addr += addr_offset;
					SET_DATA_MODE_OUT;
					gpio_put_masked(DATA_PIN_MASK, *((BYTE *)(sector_map[(addr >> 9)] + (addr & 0x1ff)))
													<< 16);
					/*
					Wait for the cycle to complete before relasing the data. If we
					release it to soon the data is intermittantly missed. This caused 
					many cartridges to be flaky. We don't need more CPU sppeed, just 
					the waiting works fine.
					*/
					while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
						// wait for the bus to be released
					}
					// release the data bus only after the read cycle has ended
					SET_DATA_MODE_IN;
				}
				if ((bh.hs != 0) && (bh.hs < 4))
					bh.hs = 0; /* a read above $C000: not the BIOS start sequence */
			}
		}
	}
}

__attribute__((optimize("O3"))) void __not_in_flash_func(run_lord_of_Dungeons()) {
	uint32_t addr;
	uint32_t pins;

	while (cart_type > 0) {
		pins = gpio_get_all();
		if ((pins & FLAG_MASK) != 0x0f000000) {
			addr = (pins & BUS_PIN_MASK);
			if (addr < (24 * 1024)) {
				SET_DATA_MODE_OUT;
				gpio_put_masked(DATA_PIN_MASK, *((BYTE *)(sector_map[(addr >> 9)] + (addr & 0x1ff)))
				                                   << 16);
				/*
				Wait for the cycle to complete before relasing the data. If we
				release it to soon the data is intermittantly missed. This caused 
				many cartridges to be flaky. We don't need more CPU speed, just 
				the waiting works fine.
				*/
				while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
				}
				SET_DATA_MODE_IN;
			} else {
				addr &= 0x6fff;
				if (addr >= 0x6800) {
					SET_DATA_MODE_OUT;
					gpio_put_masked(DATA_PIN_MASK, save_data.ram[addr & 0x7ff] << 16);
					/*
					Wait for the cycle to complete before relasing the data. If we
					release it to soon the data is intermittantly missed. This caused 
					many cartridges to be flaky. We don't need more CPU speed, just 
					the waiting works fine.
					*/
					while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
					}
					SET_DATA_MODE_IN;
				} else {
					pins = gpio_get_all();
					do {
						save_data.ram[addr & 0x7ff] = (BYTE)((pins & DATA_PIN_MASK) >> 16);
						pins = gpio_get_all();
					} while ((pins & FLAG_MASK) != 0x0f000000);
				}
			}
		}
	}
}

//////////////////////////////////////////////////////////////////////////////////////////
//
//
//
//////////////////////////////////////////////////////////////////////////////////////////
EEPROM_INLINE void eeprom_tx_step(void) {
	uint32_t t = eeprom.txreg;
	if ((t & 0xFFu) == 0u) { /* 8 bits sent: release for ACK */
		eeprom_sda_out = 1;
		eeprom.mode = M_ACK_IN;
	} else {
		eeprom_sda_out = (t >> 8) & 1u;
		eeprom.txreg = t << 1;
	}
}

EEPROM_INLINE void eeprom_tx_load(void) {
	eeprom.txreg = ((uint32_t)save_data.ram[eeprom.addr] << 1) | 1u;
	eeprom.mode = M_TX;
	eeprom_tx_step();
}

EEPROM_INLINE void eeprom_byte_done(uint32_t v) {
	switch (eeprom.what) {
		case W_DEV:
			if ((v & 0xF0u) != 0xA0u) {
				eeprom.mode = M_IDLE; /* not us: no ACK */
				return;
			}
			if (eeprom.two_byte) { /* 24C256 */
				if (((v >> 1) & 7u) != eeprom.cs) {
					eeprom.mode = M_IDLE;
					return;
				}
			} else {                              /* 24C08: A9:A8 here */
				eeprom.dev_hi = (v & 0x06u) << 7; /* (v>>1 & 3) << 8 */
				if (v & 1u)                       /* read: keep A7:A0 */
					eeprom.addr = eeprom.dev_hi | (eeprom.addr & 0xFFu);
			}
			eeprom.what = (v & 1u) ? W_READ : (eeprom.two_byte ? W_AHI : W_ALO);
			break;
		case W_AHI:
			eeprom.addr_hi = v;
			eeprom.what = W_ALO;
			break;
		case W_ALO:
			eeprom.addr = (eeprom.two_byte ? ((eeprom.addr_hi << 8) | v) : (eeprom.dev_hi | v)) &
			              eeprom.amask;
			eeprom.what = W_DATA;
			break;
		case W_DATA: {
			uint32_t a = eeprom.addr;
			save_data.ram[a] = (uint8_t)v;
			eeprom.addr = (a & ~eeprom.pmask) | ((a + 1u) & eeprom.pmask);
			break;
		}
		default: /* W_READ: no RX */
			eeprom.mode = M_IDLE;
			return;
	}
	eeprom.mode = M_ACK_PRE; /* ACK on next fall */
}

void __not_in_flash_func(eeprom_update)(uint32_t scl, uint32_t sda) {
	if (scl) {
		if (eeprom.scl) {
			if (sda != eeprom.sda) { /* START / STOP */
				eeprom_sda_out = 1;
				if (!sda) {
					eeprom.mode = M_RX;
					eeprom.what = W_DEV;
					eeprom.sh = 1u;
				} else {
					eeprom.mode = M_IDLE;
				}
			}
		} else { /* SCL rising */
			uint32_t m = eeprom.mode;
			if (m == M_RX) {
				uint32_t s = (eeprom.sh << 1) | sda;
				eeprom.sh = s;
				if (s & 0x100u)
					eeprom_byte_done(s & 0xFFu);
			} else if (m == M_ACK_IN) {
				eeprom.acked = !sda;
			}
		}
	} else if (eeprom.scl) { /* SCL falling */
		switch (eeprom.mode) {
			case M_TX:
				eeprom_tx_step();
				break;
			case M_ACK_PRE:
				eeprom_sda_out = 0; /* drive ACK */
				eeprom.mode = M_ACK_HOLD;
				break;
			case M_ACK_HOLD:
				eeprom_sda_out = 1;
				if (eeprom.what == W_READ) {
					eeprom_tx_load();
				} else {
					eeprom.mode = M_RX;
					eeprom.sh = 1u;
				}
				break;
			case M_ACK_IN:
				eeprom.addr = (eeprom.addr + 1u) & eeprom.amask; /* pointer advances */
				if (eeprom.acked) {                              /* even after a NACK */
					eeprom_tx_load();
				} else {
					eeprom_sda_out = 1;
					eeprom.mode = M_IDLE;
				}
				break;
			default:
				break;
		}
	}
	eeprom.scl = scl;
	eeprom.sda = sda;
}

void ee_init(eeprom_type_t type, uint8_t cs) {
	uint32_t size;
	if (type == EE_24C256) {
		size = 32768u;
		eeprom.pmask = 63u;
		eeprom.two_byte = 1u;
	} else {
		size = 1024u;
		eeprom.pmask = 15u;
		eeprom.two_byte = 0u;
	}
	eeprom.amask = size - 1u;
	eeprom.cs = cs & 7u;
	eeprom.scl = eeprom.sda = 1u;
	eeprom_sda_out = 1u;
	eeprom.mode = M_IDLE;
}

/////////////////////////////////////////////////////////////////////////////////////
//
//
//
/////////////////////////////////////////////////////////////////////////////////////

__attribute__((optimize("O3"))) void __not_in_flash_func(run_activision()) {
	uint32_t addr;
	uint32_t pins;
	uint32_t scl_in, sda_in;
	uint32_t addr_offset = 0x0;
	uint32_t cart_scl = 1u;
	uint32_t cart_sda = 1u;

	ee_init(save_data.cart_size > (1 * 1024) ? EE_24C256 : EE_24C08, 0x50);
	cart_scl = 1u;
	cart_sda = 1u;
	boot_hook_t bh;
	boot_hook_init(&bh, 0);
	while (cart_type > 0) {
		pins = gpio_get_all();
		addr = (pins & BUS_PIN_MASK);
		if ((pins & FLAG_MASK) != 0xf000000) {
			if (addr < 0x4000) {
				SET_DATA_MODE_OUT;
				gpio_put_masked(DATA_PIN_MASK, *((BYTE *)(sector_map[(addr >> 9)] + (addr & 0x1ff)))
				                                   << 16);
				/* boot check after the byte is out, so normal reads are not delayed */
				if ((bh.hs != 0) || (addr < 0x0C)) {
					int r = boot_hook(addr, &bh);
					if (r >= 0)
						gpio_put_masked(DATA_PIN_MASK, (uint32_t)r << 16);
				}
				if (addr == 0x0000) {
					cart_scl = 1u;
					cart_sda = 1u;
				}
				/*
				Wait for the cycle to complete before releasing the data, as the
				other loops do. This wait was missing here, so the bus was released
				as soon as the byte was put out.
				*/
				while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
				}
				SET_DATA_MODE_IN;
			} else {
				if (addr < 0x7f80) {
					addr += addr_offset;
					SET_DATA_MODE_OUT;
					gpio_put_masked(DATA_PIN_MASK,
					                *((BYTE *)(sector_map[(addr >> 9)] + (addr & 0x1ff))) << 16);
					/*
					Wait for the cycle to complete before relasing the data. If we
					release it to soon the data is intermittantly missed. This caused 
					many cartridges to be flaky. We don't need more CPU sppeed, just 
					the waiting works fine.
					*/
					while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
					}
					SET_DATA_MODE_IN;
				} else if (addr < 0x7f90) {
					SET_DATA_MODE_OUT;
					gpio_put_masked(
					    DATA_PIN_MASK,
					    ((sda_in & eeprom_sda_out)
					         ? *((BYTE *)(sector_map[(0xFF80 >> 9)] + (0xFF80 & 0x1ff)))
					         : *((BYTE *)(sector_map[(0xBF80 >> 9)] + (0xBF80 & 0x1ff))))
					        << 16);
					/*
					Wait for the cycle to complete before relasing the data. If we
					release it to soon the data is intermittantly missed. This caused 
					many cartridges to be flaky. We don't need more CPU speed, just 
					the waiting works fine.
					*/
					while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
					}
					SET_DATA_MODE_IN;
				} else if (addr < 0x7fa0) {
					addr_offset = 0;
				} else if (addr < 0x7fb0) {
					addr_offset = 0x4000;
				} else if (addr < 0x7fc0) {
					addr_offset = (uint32_t)(2 * 0x4000);
				} else if (addr < 0x7fd0) {
					scl_in = 0x00U;
					eeprom_update(scl_in, sda_in);
					while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
					}
				} else if (addr < 0x7fe0) {
					scl_in = 0x01U;
					eeprom_update(scl_in, sda_in);
					while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
					}
				} else if (addr < 0x7ff0) {
					sda_in = 0x00U;
					eeprom_update(scl_in, sda_in);
					while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
					}
				} else if (addr <= 0x7fff) {
					sda_in = 0x01U;
					eeprom_update(scl_in, sda_in);
					while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
					}
				}
				if ((bh.hs != 0) && (bh.hs < 4))
					bh.hs = 0; /* a read above $C000: not the BIOS start sequence */
			}
		}
	}
}

__attribute__((optimize("O3"))) void __not_in_flash_func(run_std_cart()) {
	uint32_t addr;
	uint32_t pins;
	boot_hook_t bh;
	boot_hook_init(&bh, 0);

	while (cart_type > 0) {
		pins = gpio_get_all();
		if ((pins & FLAG_MASK) != 0x0f000000) {
			addr = (pins & BUS_PIN_MASK);
			SET_DATA_MODE_OUT;
			gpio_put_masked(DATA_PIN_MASK, *((BYTE *)(sector_map[(addr >> 9)] + (addr & 0x1ff))) << 16);
			/* boot check after the byte is out, so normal reads are not delayed */
			if ((bh.hs != 0) || (addr < 0x0C)) {
				int r = boot_hook(addr, &bh);
				if (r >= 0)
					gpio_put_masked(DATA_PIN_MASK, (uint32_t)r << 16);
			}
			/*
			Wait for the cycle to complete before relasing the data. If we
			release it to soon the data is intermittantly missed. This caused 
			many cartridges to be flaky. We don't need more CPU speed, just 
			the waiting works fine.
			*/
			while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
			}
			SET_DATA_MODE_IN;
		}
	}
}

/*
 Theory of Operation
 -------------------
 Colecovision sends command to mcu on cart by writing to F000 (CMD), F001 (parameter) and menu (E002-E641) 
 Colecovision must be running from RAM when it sends a command, since the mcu on the cart will
 go away at that point. Colecovision polls 6001 until it reads $1.
*/

__attribute__((optimize("O3"))) void __not_in_flash_func(core1_main()) {
	uint32_t addr;
	uint32_t pins;
	uint32_t bank = 0;

	gpio_set_dir_in_masked(ALWAYS_IN_MASK);
	// Initial conditions
	SET_DATA_MODE_IN;

	while (1) {
		while (cart_type == 0) {
			pins = gpio_get_all();
			uint8_t enable_bank = ((pins & FLAG_MASK) >> FCE0_PIN);
			if (enable_bank != 0b1111) {
				addr = (pins & BUS_PIN_MASK);
				if (enable_bank == 0b0111) {
					if ((addr >= 0x7000)) {
						if (addr >= 0x7100) {
							SET_DATA_MODE_OUT;
							gpio_put_masked(DATA_PIN_MASK, rom_buffer[addr] << 16);
							//							gpio_put_masked(DATA_PIN_MASK, _acsplash[addr] << 16);
							/*
							Wait for the cycle to complete before relasing the data. If we
							release it to soon the data is intermittantly missed. This caused 
							many cartridges to be flaky. We don't need more CPU sppeed, just 
							the waiting works fine.
							*/
							while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
							}
							SET_DATA_MODE_IN;
							rom_buffer[0xf001] = (addr - 0x7100);
						} else {
							SET_DATA_MODE_OUT;
							gpio_put_masked(DATA_PIN_MASK, rom_buffer[addr] << 16);
							//							gpio_put_masked(DATA_PIN_MASK, _acsplash[addr] << 16);
							/*
							Wait for the cycle to complete before relasing the data. If we
							release it to soon the data is intermittantly missed. This caused 
							many cartridges to be flaky. We don't need more CPU sppeed, just 
							the waiting works fine.
							*/
							while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
							}
							SET_DATA_MODE_IN;
							rom_buffer[0xf000] = (addr - 0x7000);
						}
					}
				} else {
					SET_DATA_MODE_OUT;
					gpio_put_masked(DATA_PIN_MASK, rom_buffer[addr] << 16);
					//					gpio_put_masked(DATA_PIN_MASK, _acsplash[addr] << 16);
					/*
					Wait for the cycle to complete before relasing the data. If we
					release it to soon the data is intermittantly missed. This caused 
					many cartridges to be flaky. We don't need more CPU sppeed, just 
					the waiting works fine.
					*/
					while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
					}
					SET_DATA_MODE_IN;
				}
			}
		} // game choosen at this point!
		if (cart_type == 1) {
			run_std_cart();
		}
		if ((cart_type >= 4) && (cart_type <= 10)) { //MegaCarts
			run_mega_cart();
		}
		if (cart_type == 3) { //Lord of the Dungeons with save RAM support
			run_lord_of_Dungeons();
		}
		if (cart_type == 2) {
			run_activision();
		}
		if (cart_type < 0) {
			bool display_saving_msg = false;
			bool first_loop = true;
			cart_loading = true;
			/* RAM copies: this loop must not touch flash, so core0 can write flash meanwhile */
			const BYTE *special_rom = savingmsg_ram;
			if (cart_type == -2) {
				display_saving_msg = true;				
			}
			while (cart_type < 0) {
				if (first_loop) {
					first_loop = false;
					reset();
				}
				pins = gpio_get_all();
				if ((pins & FLAG_MASK) != 0x0f000000) {
					addr = (pins & BUS_PIN_MASK);
					SET_DATA_MODE_OUT;
					switch (addr) {
						case 0x440:
							/* savingmsgscreen: $A5 = blank the lines, anything else = show the message */
							gpio_put_masked(DATA_PIN_MASK, display_saving_msg ? 0x00a50000 : 0x00);
							cart_loop_started = true;
							break;
						case 0x441:
							gpio_put_masked(DATA_PIN_MASK, cart_loading ? 0x00 : 0x00a50000);
							cart_loop_started = true;
							break;
						case 0x442:
							gpio_put_masked(DATA_PIN_MASK, cart_loading ? 0x00 : 0x005a0000);
							cart_loop_started = true;
							break;
						case 0x443:
							gpio_put_masked(DATA_PIN_MASK, 0x00);
							cart_type = pending_cart_type;
							cart_loop_started = true;
							break;
						default:
							gpio_put_masked(DATA_PIN_MASK, (savingmsg_ram[addr]) << 16);
							break;
					}
					/*
					Wait for the cycle to complete before relasing the data. If we
					release it to soon the data is intermittantly missed. This caused 
					many cartridges to be flaky. We don't need more CPU sppeed, just 
					the waiting works fine.
					*/
					while ((gpio_get_all() & FLAG_MASK) != 0x0f000000) {
					}
					SET_DATA_MODE_IN;
				}
//				core1_live_count++;
			}
		}
	}
}

#pragma GCC pop_options

////////////////////////////////////////////////////////////////////////////////////
//                     MENU Reset
////////////////////////////////////////////////////////////////////////////////////
/*
reset() is called from core1's special-cart loop, which must not touch flash
while core0 writes flash. So these run from RAM, and wait on the hardware
timer directly instead of calling sleep_ms() (which lives in flash).
*/
static inline void __not_in_flash_func(ram_delay_us)(uint32_t us) {
	uint32_t start = timer_hw->timerawl;
	while ((uint32_t)(timer_hw->timerawl - start) < us) {
	}
}

void __not_in_flash_func(flexible_reset)(uint loop_count) {

	if (loop_count > 0) {
		for (int i = 0; i < 6; i++) {
			//while (((gpio_get_all() & FLAG_MASK)>>FCE0_PIN)!=0b1111);
			SET_DATA_MODE_OUT;
			gpio_put_masked(DATA_PIN_MASK, 0xc7 << 16);
			ram_delay_us(5000);
			SET_DATA_MODE_IN;
		}
	}
}

void __not_in_flash_func(reset)() {
	flexible_reset(3);
}

/*
Park core0 for good once a game has been handed to core1. Runs from RAM with
interrupts disabled, so core0 never fetches code from flash again (no timer,
USB or sleep code). Any flash access by core0 competes with core1 for the XIP
cache/QSPI bus and can make core1 serve a byte too late (e.g. the Ghosts'n
Goblins ROM checksum failed when core0 woke every 100 ms). Never returns.
*/
static void __no_inline_not_in_flash_func(park_core0)(void) {
	/*
	Interrupts must be off: the USB stdio and timer interrupt handlers run from
	flash and would keep competing with core1 for the XIP cache while it serves
	the game (late bytes, e.g. a bad header -> "please insert cartridge").
	ram_delay_us() polls the timer register, so it works with interrupts off.
	*/
	(void)save_and_disable_interrupts();
	while (1) {
		__wfi();
	}
}

////////////////////////////////////////////////////////////////////////////////////

int entry_compare(const void *p1, const void *p2) {
	dir_entry_t *e1 = (dir_entry_t *)p1;
	dir_entry_t *e2 = (dir_entry_t *)p2;
	if (e1->is_dir && !e2->is_dir)
		return -1;
	else if (!e1->is_dir && e2->is_dir)
		return 1;
	else
		return strcasecmp(e1->long_filename, e2->long_filename);
}

char *get_filename_ext(char *filename) {
	char *dot = strrchr(filename, '.');
	if (!dot || dot == filename)
		return "";
	return dot + 1;
}

int is_valid_file(char *filename) {
	char *ext = get_filename_ext(filename);
	if (strcasecmp(ext, "BIN") == 0 || strcasecmp(ext, "ROM") == 0 || strcasecmp(ext, "CV"))
		return 1;
	return 0;
}

// polyfill :-)
char *stristr(const char *str, const char *str_search) {
	char *sors, *subs, *res = NULL;
	if ((sors = strdup(str)) != NULL) {
		if ((subs = strdup(str_search)) != NULL) {
			res = strstr(strlwr(sors), strlwr(subs));
			if (res != NULL) {
				res = (char *)str + (res - sors);
			}
			free(subs);
		}
		free(sors);
	}
	return res;
}

int scan_files(char *path, char *search) {
	FRESULT res;
	DIR dir;
	UINT i;

	res = f_opendir(&dir, path);
	if (res == FR_OK) {
		for (;;) {
			if (num_dir_entries == 99)
				break;
			res = f_readdir(&dir, &fno);
			if (res != FR_OK || fno.fname[0] == 0)
				break;
			if (fno.fattrib & (AM_HID | AM_SYS))
				continue;
			if (fno.fattrib & AM_DIR) {
				i = strlen(path);
				strcat(path, "/");
				if (fno.altname[0]) // no altname when lfn is 8.3
					strcat(path, fno.altname);
				else
					strcat(path, fno.fname);
				if (strlen(path) >= 210)
					continue; // no more room for path in DIR_ENTRY
				res = scan_files(path, search);
				if (res != FR_OK)
					break;
				path[i] = 0;
			} else if (is_valid_file(fno.fname)) {
				char *match = stristr(fno.fname, search);
				if (match) {
					dir_entry_t *dst = (dir_entry_t *)&file_table[0];
					dst += num_dir_entries;
					// fill out a record
					dst->is_dir = (match == fno.fname) ? 1 : 0; // use this for a "score"
					strncpy(dst->long_filename, fno.fname, 31);
					dst->long_filename[31] = 0;
					// 8.3 name
					if (fno.altname[0])
						strcpy(dst->filename, fno.altname);
					else { // no altname when lfn is 8.3
						strncpy(dst->filename, fno.fname, 12);
						dst->filename[12] = 0;
					}
					// full path for search results
					strcpy(dst->full_path, path);

					num_dir_entries++;
				}
			}
		}
		f_closedir(&dir);
	}
	return res;
}

int search_directory(char *path, char *search) {
	static char path_buf[256];
	strcpy(path_buf, path);
	num_dir_entries = 0;
	int i;
	FATFS fat_fs;

	if (f_mount(&fat_fs, "", 1) == FR_OK) {
		if (scan_files(path_buf, search) == FR_OK) {
			// sort by score, name
			qsort((dir_entry_t *)&file_table[0], num_dir_entries, sizeof(dir_entry_t),
			      entry_compare);
			dir_entry_t *dst = (dir_entry_t *)&file_table[0];
			// re-set the pointer back to 0
			for (i = 0; i < num_dir_entries; i++)
				dst[i].is_dir = 0;
			return 1;
		}
	}
	strcpy(error_buf, "Problem searching flash");
	return 0;
}

int read_directory(char *path) {
	int ret = 0;
	num_dir_entries = 0;
	memset(&file_table[0], 0, sizeof(file_table));
	dir_entry_t *dst = (dir_entry_t *)&file_table[0];

	if (!fatfs_is_mounted())
		mount_fatfs_disk();

	FATFS fat_fs;
	if (f_mount(&fat_fs, "", 1) == FR_OK) {
		DIR dir;
		if (f_opendir(&dir, path) == FR_OK) {
			while (num_dir_entries < 99) {
				if (f_readdir(&dir, &fno) != FR_OK || fno.fname[0] == 0)
					break;
				if (fno.fattrib & (AM_HID | AM_SYS))
					continue;
				dst->is_dir = fno.fattrib & AM_DIR ? 1 : 0;
				if (!dst->is_dir)
					if (!is_valid_file(fno.fname))
						continue;
				// copy file record to first ram block
				// long file name
				strncpy(dst->long_filename, fno.fname, 31);
				dst->long_filename[31] = 0;
				// 8.3 name
				if (fno.altname[0])
					strcpy(dst->filename, fno.altname);
				else { // no altname when lfn is 8.3
					strncpy(dst->filename, fno.fname, 12);
					dst->filename[12] = 0;
				}
				dst->full_path[0] = 0; // path only for search results
				dst++;
				num_dir_entries++;
			}
			f_closedir(&dir);
		} else
			strcpy(error_buf, "Can't read directory");
		f_mount(0, "", 1);
		qsort((dir_entry_t *)&file_table[0], num_dir_entries, sizeof(dir_entry_t), entry_compare);
		ret = 1;
	} else
		strcpy(error_buf, "Can't read flash memory");
	return ret;
}

/* Build "<name without extension>.sav" in out.
   Returns 0 on success, -1 if out is too small. */
int make_sav_name(const char *name, char *out, size_t out_size) {
	/* find the start of the last path component, so dots in directories are ignored */
	const char *base = name;
	for (const char *p = name; *p; p++)
		if (*p == '/' || *p == '\\')
			base = p + 1;

	/* last dot in the filename; a leading dot (".hidden") is not an extension */
	const char *dot = strrchr(base, '.');
	size_t stem = (dot && dot != base) ? (size_t)(dot - name) : strlen(name);

	if (stem + sizeof ".sav" > out_size)
		return -1; /* ".sav" plus NUL = 5 bytes */
	memcpy(out, name, stem);
	memcpy(out + stem, ".sav", sizeof ".sav");
	return 0;
}

int filesize_ext(char *filename, bool no_led_error) {
	FATFS fat_fs;
	FRESULT fr;
	FIL fil;
	UINT br = 0;
	int file_length = 0;
	uint16_t file_checksum;
	static char tmp_filename[320];

	if (f_mount(&fat_fs, "", 1) != FR_OK) {
		error(1);
		return 0;
	}

	if (f_open(&fil, filename, FA_READ) != FR_OK) {
		if (!no_led_error)
			error(2);
		goto cleanup;
	}

	//int bytes_to_read = 128 * 1024;
	file_length = f_size(&fil);
	rom_size = file_length;
	memset(file_header, 0, sizeof(file_header));
	unsigned char *dst = &file_header[0];

	f_read(&fil, dst, sizeof(file_header), &br);
closefile:
	f_close(&fil);
cleanup:
	f_mount(0, "", 0);
	memset(save_data.cart_info, 0, sizeof(save_data.cart_info));
	detected_cart_type = 1;
	if (rom_size > (32 * 1024))
		detected_cart_type = 4;
	if (rom_size > 64 * 1024)
		detected_cart_type = 5;
	if (rom_size > 128 * 1024)
		detected_cart_type = 6;
	if (rom_size > 256 * 1024)
		detected_cart_type = 7;
	if (rom_size > 512 * 1024)
		detected_cart_type = 8;
	if (rom_size > 1024 * 1024)
		detected_cart_type = 9;
	if (rom_size > 2048 * 1024)
		detected_cart_type = 10;

	file_checksum = 0;
	for (uint i = 0; i < sizeof(file_header); i++) {
		file_checksum += file_header[i];
	}

	/*
	Test for Magic Number of the Activision PCB cart bank switching.
	These only support four banks of 16k so limit the size check.
	*/
	if ((((file_header[0] == 0x55) && (file_header[1] == 0xAA)) ||
	     (memcmp(file_header, "COPYRIGHT SOUNDIC", 17) == 0)) &&
	    (rom_size <= 64 * 1024) && (rom_size > 32 * 1024)) {
		detected_cart_type = 2;
		save_data.cart_size = 1024u;
		// Is this the Boxxle cart?
		if (file_checksum == 22881)
			save_data.cart_size = (32U * 1024U);
		strcpy(save_data.cart_info, auto_save_header);
		strcat(save_data.cart_info, filename);
		// Initialize the eeprom in case we don't hasve a file to load.
		memset(save_data.ram, 0xff, sizeof(save_data.ram));
		/*
		Restore to saved data if it exists.
		*/
		if (!fatfs_is_mounted()) {
			mount_fatfs_disk();
		}
		fr = f_mount(&fat_fs, "", 1);
		if (fr == FR_OK) {
			make_sav_name(filename, tmp_filename, sizeof(tmp_filename));
			// 2. Open the file for reading
			fr = f_open(&fil, tmp_filename, FA_READ);
			if (fr == FR_OK) {
				uint br;
				f_read(&fil, save_data.ram, save_data.cart_size, &br);
				// 4. Close the file and unmount when done
				f_close(&fil);
			}
			f_mount(&fat_fs, "", 0);
		}
	}
	/*
	Detect Lord of Dungeons which has special 2k RAM at OxE000
	*/
	if ((((file_header[0] == 0x55) && (file_header[1] == 0xAA)) && (file_checksum == 0x232a)) &&
	    (rom_size <= 32 * 1024)) {
		detected_cart_type = 3;
		strcpy(save_data.cart_info, auto_save_header);
		strcat(save_data.cart_info, filename);
		save_data.cart_size = (2 * 1024);
		/*
		Restore to saved data if it exists.
		*/
		if (!fatfs_is_mounted()) {
			mount_fatfs_disk();
		}
		fr = f_mount(&fat_fs, "", 1);
		if (fr == FR_OK) {
			make_sav_name(filename, tmp_filename, sizeof(tmp_filename));
			// 2. Open the file for reading
			fr = f_open(&fil, tmp_filename, FA_READ);
			if (fr == FR_OK) {
				uint br;
				f_read(&fil, save_data.ram, save_data.cart_size, &br);
				// 4. Close the file and unmount when done
				f_close(&fil);
			}
			f_mount(&fat_fs, "", 0);
		}
	}
	return file_length;
}

int filesize(char *filename) {
	return filesize_ext(filename, false);
}

/* write test file from ROM */

int write_file(char *filename) {
	FATFS fat_fs;
	UINT bw = 0;

	if (f_mount(&fat_fs, "", 1) != FR_OK) {
		error(7);
	}
	unsigned char *dst = &rom_buffer[0];
	// read the file to flash RAM

	FIL fil2;
	if (f_open(&fil2, filename, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) {
		error(4);
		goto cleanup;
	}
	// read the file to flash RAM
	if (f_write(&fil2, dst, sizeof(rom_buffer) - 1, &bw) != FR_OK) {
		error(5);
		goto closefile;
	}
closefile:
	f_close(&fil2);

cleanup:
	f_mount(0, "", 1);

	return bw;
}

/////////////////////////////////////////////////////////////////////////////////
//
// load file in  ROM
//
/////////////////////////////////////////////////////////////////////////////////
int load_file(char *filename) {
	FATFS fat_fs;
	UINT br = 0;
	UINT bw = 0;

	if (f_mount(&fat_fs, "", 1) != FR_OK) {
		error(1);
	}
	FIL fil;
	if (f_open(&fil, filename, FA_READ) != FR_OK) {
		error(2);
	}
	br = f_size(&fil);
	f_map_sectors(&fil, &sector_map[0], br);

	f_close(&fil);
cleanup:
	f_mount(0, "", 1);

	return br;
}

////////////////////////////////////////////////////////////////////////////////////
//                     filelist
////////////////////////////////////////////////////////////////////////////////////

void list_page(dir_entry_t *en, int first, int end) {
	char long_name[32];
	char tmp[32];

	memset(&rom_buffer[MB_NAMES], 32, 32 * 20);
	for (int i = 0; i < 32 * 20; i++)
		rom_buffer[MB_NAMES + i] = 0;
	for (int n = 0; n < (end - first); n++) {
		memset(long_name, 0, 32);

		if (en[n + first].is_dir) {
			strcpy(long_name, "[");
			rom_buffer[MB_ISDIR + n] = 1;
			strcat(long_name, en[n + first].long_filename);
			strcat(long_name, "]");
		} else {
			rom_buffer[MB_ISDIR + n] = 0;
			strcpy(long_name, en[n + first].long_filename);
			/// rimuovo il .bin
			memset(tmp, 0, sizeof(tmp));
			int j = 32;
			int dot = 0;
			while ((long_name[j] != '.') && (j > 0)) {
				dot = j;
				j--;
			}
			for (int i = 0; i < j; i++)
				tmp[i] = long_name[i];
			tmp[j] = 0;
			memcpy(long_name, tmp, sizeof(tmp));
		}

		for (int i = 0; i < 31; i++) {
			rom_buffer[MB_NAMES + i + (n * 32)] = long_name[i];
			if ((rom_buffer[MB_NAMES + i + (n * 32)]) <= 31)
				rom_buffer[MB_NAMES + i + (n * 32)] = 32;
		}
		strcpy((char *)&file_names[32 * n], long_name);
	}
	//ROM[7130]=da;ROM[7131]=a;ROM[7132]=num_dir_entries;
}

////////////////////////////////////////////////////////////////////////////////////
//                     ColecoMenu
////////////////////////////////////////////////////////////////////////////////////
void coleco_menu(int action) { // 1=start,2=next page, 3=prev page, 4=dir up
	int file_index = 0;
	int page_count = 0;
	int ret = 0;
	static int root_pos[255];

	switch (action) {
		case 1:
			/////////////////// TIPO 1 ///////////////////
			ret = read_directory(cur_path);
			if (!(ret))
				error(1);
			page_count = 20;
			if (page_count > num_dir_entries)
				page_count = num_dir_entries;
			page_end = page_first + page_count;
			list_page((dir_entry_t *)&file_table[0], page_first, page_end);
			//sleep_ms(1400);
			break;
		case 2:
			/////////////////// TIPO 2 ///////////////////
			if (page_end < num_dir_entries) {
				page_count = 20;
				if ((page_end + page_count) > num_dir_entries)
					page_count = num_dir_entries - page_end;
				page_first = page_end;
				page_end = page_first + page_count;
				list_page((dir_entry_t *)&file_table[0], page_first, page_end);
			}
			break;
		case 3:
			/////////////////// TIPO 3 ///////////////////
			if (page_first >= 20) {
				page_first = page_first - 20;
				page_end = page_first + 20;
				list_page((dir_entry_t *)&file_table[0], page_first, page_end);
			}
			break;
	}
}
////////////////////////////////////////////////////////////////////////////////////
//                     Directory Up
////////////////////////////////////////////////////////////////////////////////////
void dir_up() {
	int len = strlen(cur_path);
	if (len > 0) {
		while (len && cur_path[--len] != '/')
			;
		cur_path[len] = 0;
	}
}
////////////////////////////////////////////////////////////////////////////////////
//                     LOAD Game
////////////////////////////////////////////////////////////////////////////////////
void load_game() {
	int file_index = 0;
	char long_name[33];

	file_index = rom_buffer[0xf001] + page_first - 1;
	dir_entry_t *entry = (dir_entry_t *)&file_table[0];

	strcpy(long_name, entry[file_index].long_filename);
	if (entry[file_index].is_dir) { // directory
		last_pos = page_first;
		strcat(cur_path, "/");
		strcat(cur_path, entry[file_index].filename);
		rom_buffer[0xf000] = 1; // re-read dir, path is changed
		coleco_menu(1);
	} else {
		memset(path, 0, sizeof(path));
		strcat(path, cur_path);
		strcat(path, "/");
		strcat(path, long_name);

		for (int i = 0; i < sizeof(path); i++)
			rom_buffer[MB_NAMES + i] = path[i];
		rom_size = filesize(path);
		char str[8];
		memset(str, 32, 8);
		sprintf(str, "%d", rom_size);
		for (int i = 0; i < 8; i++) {
			rom_buffer[MB_NAMES + 32 + i] = str[i];
		}
		if (detected_cart_type == 2) {
			rom_buffer[MB_NAMES + 42] = 'B';
			rom_buffer[MB_NAMES + 43] = 'S';
		} else if (detected_cart_type == 3) {
			rom_buffer[MB_NAMES + 42] = 'B';
			rom_buffer[MB_NAMES + 43] = '3';
		} else if (detected_cart_type == 4) {
			rom_buffer[MB_NAMES + 42] = 'B';
			rom_buffer[MB_NAMES + 43] = '4';
		} else if (detected_cart_type == 5) {
			rom_buffer[MB_NAMES + 42] = 'B';
			rom_buffer[MB_NAMES + 43] = '5';
		} else if (detected_cart_type == 6) {
			rom_buffer[MB_NAMES + 42] = 'B';
			rom_buffer[MB_NAMES + 43] = '6';
		} else if (detected_cart_type == 7) {
			rom_buffer[MB_NAMES + 42] = 'B';
			rom_buffer[MB_NAMES + 43] = '7';
		} else if (detected_cart_type == 8) {
			rom_buffer[MB_NAMES + 42] = 'B';
			rom_buffer[MB_NAMES + 43] = '8';
		} else {
			rom_buffer[MB_NAMES + 42] = 'N';
			rom_buffer[MB_NAMES + 43] = 'B';
		}

		/*
		Pause long enough to read Coleco screen in case info 
		needed for debugging/issue reproduction.
		*/
		//sleep_ms(2500);

		/*
		Save the last cart path to the configuration file so it can be remembered on next boot.
		*/
		strcpy(config.last_cart, path);
		/*
		Set to an invalid rom type so the _not_in_rom will not
		process data requests while loading.
		*/
		pending_cart_type = detected_cart_type;
		cart_loop_started = false;
		cart_type = -1;
		/*
		Give the Coleco 250 ms to reach the handshake reads before resetting it
		again. The saving screen needs ~40 ms after a reset to get there; the old
		loop-count watchdog reset it every ~30 ms, so it never got there.
		*/
		absolute_time_t next_reset = make_timeout_time_ms(250);
		while (!cart_loop_started) {
#ifndef pencil
			if (time_reached(next_reset)) {
				reset();
				next_reset = make_timeout_time_ms(250);
			}
#endif
		}
		int br = load_file(path); // load rom in files[]
		// If RememberLastCart is off, we don't save it.
		if (config.remember_last_cart) {
			/*
			Core1 keeps serving the wait-for-reset cart while we write: its loop
			and the cart image it serves are in RAM, so it never touches flash.
			cart_loading is still true, so the Coleco will not switch to the game
			(which is served from flash) until after this write has finished.
			*/
			write_config_values("/picoleco.cfg");
		}
		/* DIAGNOSTIC: hold the black wait screen for 3 s so it can be seen. Remove when done. */
		//sleep_ms(3000);
		cart_loading = false;
		/*
		The game is now served by core1: park core0 in RAM so it never touches flash.
		*/
		park_core0();
	}
}

//////////////////////////////////////////////////////////////////////////
// Read the configuration values
//////////////////////////////////////////////////////////////////////////
FRESULT read_config_values(const char *filename, struct config_data *config) {
	FATFS fs;
	FIL fil;
	FRESULT fr;

	if (!fatfs_is_mounted()) {
		mount_fatfs_disk();
	}

	fr = f_mount(&fs, "", 1);
	if (fr != FR_OK) {
		return FR_NO_FILESYSTEM;
	}

	// 2. Open the file for reading
	fr = f_open(&fil, filename, FA_READ);
	if (fr != FR_OK) {
		f_unmount("");
		return FR_NO_FILE;
	}
	fil.fptr = 0; // Ensure we start reading from the beginning of the file

	// 3. Read the file in chunks (or use f_gets() for line-by-line text)
	static char buffer[320];
	memset(buffer, 0, sizeof(buffer));

	config->skip_splash = false;
	config->remember_last_cart = false;
	config->skip_cart_data_save = false;
	memset(config->last_cart, 0x00, sizeof(config->last_cart));

	while (f_gets(buffer, sizeof(buffer) - 1, &fil) != NULL) {
		buffer[strcspn(buffer, "\r\n")] = '\0';
		for (int i = 0; buffer[i] != '\0'; i++) {
			buffer[i] = (char)tolower((unsigned char)buffer[i]);
		}
		if (strcmp(buffer, "skipsplash=true") == 0) {
			config->skip_splash = true;
		} else if (strcmp(buffer, "rememberlastcart=true") == 0) {
			config->remember_last_cart = true;
		} else if (strcmp(buffer, "skipcartdatasave=true") == 0) {
			config->skip_cart_data_save = true;
		} else if (memcmp(buffer, "lastcart=", 9) == 0) {
			strncpy(config->last_cart, buffer + 9, strlen(buffer) - 9);
			config->last_cart[strlen(buffer) - 9] = '\0';
		}
	}

	// 4. Close the file and unmount when done
	f_close(&fil);
	f_mount(&fs, "", 0);

	return FR_OK;
}

//////////////////////////////////////////////////////////////////////////
// Write the configuration values
//////////////////////////////////////////////////////////////////////////
FRESULT write_config_values(const char *filename) {
	FATFS fs;
	FIL fil;
	FRESULT fr;

	if (!fatfs_is_mounted()) {
		mount_fatfs_disk();
	}

	fr = f_mount(&fs, "", 1);
	if (fr != FR_OK) {
		return FR_NO_FILESYSTEM;
	}

	// 2. Open the file for writing (create if it doesn't exist)
	fr = f_open(&fil, filename, FA_CREATE_ALWAYS | FA_WRITE);
	if (fr != FR_OK) {
		f_mount(&fs, "", 1);
		return FR_NO_FILE;
	}

	// 3. Read the file in chunks (or use f_gets() for line-by-line text)
	static char buffer[512];
	buffer[0] = '\0'; // Initialize buffer to an empty string

	strcat(buffer, "skipsplash=");
	strcat(buffer, config.skip_splash ? "true" : "false");
	strcat(buffer, "\n");
	strcat(buffer, "rememberlastcart=");
	strcat(buffer, config.remember_last_cart ? "true" : "false");
	strcat(buffer, "\n");
	strcat(buffer, "skipcartdatasave=");
	strcat(buffer, config.skip_cart_data_save ? "true" : "false");
	strcat(buffer, "\n");
	strcat(buffer, "lastcart=");
	strcat(buffer, config.last_cart);

	f_write(&fil, buffer, strlen(buffer), NULL);
	// 4. Close the file and unmount when done
	f_close(&fil);
	f_chmod(filename, AM_HID, AM_HID);
	f_mount(&fs, "", 0);

	return FR_OK;
}

////////////////////////////////////////////////////////////////////////////////////
//                     Colecovision Cart Main
////////////////////////////////////////////////////////////////////////////////////

void coleco_cart_main(uint32_t reset_reason) {

	/*
	Copy the special carts to RAM before core1 is started (see waitforreset_ram).
	*/
	memcpy(waitforreset_ram, _acwaitforreset, sizeof(waitforreset_ram));
	memcpy(savingmsg_ram, _acsavingmsgscreen, sizeof(savingmsg_ram));

	gpio_init_mask(ALL_GPIO_MASK);
	/* 
	Some of the Pico boards do not drive enough current when
	a SGM TTL is in the Coleco. We need to change the default 4ma drive 
	strength to 12ma for the data lines. This is done here.
	This was 8ma, but the Adam Expansion Module 3 + SGM + Colecovision cosole
	didn't always work at 8ma.
	*/
	gpio_set_drive_strength(D0_PIN_NUMBER, GPIO_DRIVE_STRENGTH_8MA);
	gpio_set_drive_strength(D1_PIN_NUMBER, GPIO_DRIVE_STRENGTH_8MA);
	gpio_set_drive_strength(D2_PIN_NUMBER, GPIO_DRIVE_STRENGTH_8MA);
	gpio_set_drive_strength(D3_PIN_NUMBER, GPIO_DRIVE_STRENGTH_8MA);
	gpio_set_drive_strength(D4_PIN_NUMBER, GPIO_DRIVE_STRENGTH_8MA);
	gpio_set_drive_strength(D5_PIN_NUMBER, GPIO_DRIVE_STRENGTH_8MA);
	gpio_set_drive_strength(D6_PIN_NUMBER, GPIO_DRIVE_STRENGTH_8MA);
	gpio_set_drive_strength(D7_PIN_NUMBER, GPIO_DRIVE_STRENGTH_8MA);

	/*
	Load the configurationData
	*/
	read_config_values("/picoleco.cfg", &config);

	/* 
	This is the final cart type desired (zero is the special menu screen type that
	allows communications betwwen the menu cart and the Pico code (like fetching the
	cart list).
	*/
	pending_cart_type = 0;

#ifndef pencil
	/*
	Check if the last cart needs an auto save of its data
	*/
	if ((strncmp(auto_save_header, save_data.cart_info, strlen(auto_save_header)) == 0) &&
	    (!config.skip_cart_data_save)) {
		char split_pattern[] = ":::";
		char *start = save_data.cart_info;
		char *match;
		FATFS fs;
		FRESULT fr;
		FIL fil;
		char filename[320];
		static char tmp_filename[320];

		/*
		This is the current cart type. Type -3 is for the special "savingmsgscreen.asm"
		created cart. The cart will	copy itself to the 1k Coleco ram and run from there. 
		It will then wait for the final	cart selected to load and then reset the 
		Colecovision so the final cart will be executed.
		*/
		cart_type = -2;
		/*
		Start the second core so it can start serving the cart memory to the CV
		*/
		multicore_launch_core1_with_stack(core1_main, core1_stack, sizeof(core1_stack));
		sleep_ms(10);
		char *split = strstr(save_data.cart_info, split_pattern);
		strcpy(filename, split + strlen(split_pattern));
		memset(save_data.cart_info, 0, sizeof(save_data.cart_info));

		if (make_sav_name(filename, tmp_filename, sizeof(tmp_filename)) != 0) {
			error(7);
		}

		if (!fatfs_is_mounted()) {
			mount_fatfs_disk();
		}

		fr = f_mount(&fs, "", 1);
		if (fr != FR_OK) {
			error(1);
		}

		strcat(filename, ".sav");
		// 2. Open the file for writing (create if it doesn't exist)
		fr = f_open(&fil, tmp_filename, FA_CREATE_ALWAYS | FA_WRITE);
		if (fr != FR_OK) {
			f_mount(&fs, "", 1);
			error(2);
		}
		/*
		Core1 keeps serving the saving screen during the write: its loop and
		the cart image are in RAM, so it never touches flash.
		*/
		f_write(&fil, save_data.ram, save_data.cart_size, NULL);
		// 4. Close the file and unmount when done
		f_close(&fil);
		f_chmod(tmp_filename, AM_HID, AM_HID);
		f_mount(&fs, "", 0);
	} else
#endif
	{
		/*
		This is the current cart type. Type -1 is for the special "waitforreset.asm"
		created cart. The cart will	copy itself to the 1k Coleco ram and run from there. 
		It will then wait for the final	cart selected to load and then reset the 
		Colecovision so the final cart will be executed.
		*/
		cart_type = -1;
		/*
		Start the second core so it can start serving the cart memory to the CV
		*/
		multicore_launch_core1_with_stack(core1_main, core1_stack, sizeof(core1_stack));
	}
	/*
	Copy the Menu cart to ram (the special cart above is running while we load this cart).
	*/
	memcpy(rom_buffer, _acsplash, _acsplash_size);
	/*
	See if we are to autostart the last cart that was loaded.
	If so, load it and wait for the Coleco to reset so it can run the cart.
	*/
	if ((config.remember_last_cart) && (config.last_cart[0] != 0) &&
	    (reset_reason & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_POR_BITS)) {
		/*
		Check if the last cart file exists and has content.
		*/
		if (filesize_ext(config.last_cart, false) > 0) {
			/*
			Set to an invalid rom type so the _not_in_rom will not
			process data requests while loading.
			*/
			pending_cart_type = detected_cart_type;
			cart_type = -1;
			int br = load_file(config.last_cart); // load rom in files[]
			cart_loading = false;
			/*
			The game is now served by core1: park core0 in RAM so it never touches flash.
			*/
			park_core0();
		}
	}
	cart_loading = false;

	cur_path[0] = 0;
	page_first = 0;
	/*
	We are done loading the final cart so set the flag so the WaitForReset 
	cart will reset the CV
	*/
	rom_buffer[MB_STATUS] = 0;
	cart_loading = false;

	// Initial conditions
	while (1) {
		cmd_executing = false;
		cmd = rom_buffer[0xf000];

		if ((cmd > 0) && !(cmd_executing) && (cart_type == 0)) {
			switch (cmd) {
				case 1: // read file list
					cmd_executing = true;
					rom_buffer[MB_STATUS] = 0;
					rom_buffer[0xf000] = 0;
					page_first = 0;
					coleco_menu(1);
					rom_buffer[MB_STATUS] = 1;
					break;
				case 2: // run file list
					cmd_executing = true;
					rom_buffer[MB_STATUS] = 0;
					rom_buffer[0xf000] = 0;
					load_game();
					rom_buffer[MB_STATUS] = 1;
					break;
				case 3: // next page
					cmd_executing = true;
					rom_buffer[MB_STATUS] = 0;
					rom_buffer[0xf000] = 0;
					coleco_menu(2);
					rom_buffer[MB_STATUS] = 1;
					break;
				case 4: // prev page
					cmd_executing = true;
					rom_buffer[MB_STATUS] = 0;
					rom_buffer[0xf000] = 0;
					coleco_menu(3);
					rom_buffer[MB_STATUS] = 1;
					break;
				case 5: // up dir
					cmd_executing = true;
					rom_buffer[MB_STATUS] = 0;
					rom_buffer[0xf000] = 0;
					dir_up();
					page_first = last_pos;
					coleco_menu(1);
					rom_buffer[MB_STATUS] = 1;
					break;
				case 6: // Skip Splash?
					cmd_executing = true;
					rom_buffer[MB_STATUS] = 0;
					rom_buffer[0xf000] = 0;
					rom_buffer[MB_STATUS] = config.skip_splash ? 121 : 110; // "y" or "n"
					break;
				case 7: // Get Config values?
					cmd_executing = true;
					rom_buffer[MB_STATUS] = 0;
					rom_buffer[0xf000] = 0;
					BYTE value = config.skip_splash ? 0x80 : 0x00;
					value |= config.remember_last_cart ? 0x40 : 0x00;
					value |= config.skip_cart_data_save ? 0x20 : 0x00;
#ifndef pencil
					value |= 0x01; // Dispaly saveCartData option?
#endif
					rom_buffer[MB_STATUS] = value;
					break;
				case 8: // Write Config values
					cmd_executing = true;
					rom_buffer[MB_STATUS] = 0;
					rom_buffer[0xf000] = 0;
					config.skip_splash = (rom_buffer[0xf001] & 0x80) ? true : false;
					config.remember_last_cart = (rom_buffer[0xf001] & 0x40) ? true : false;
					config.skip_cart_data_save = (rom_buffer[0xf001] & 0x20) ? true : false;
					write_config_values("/picoleco.cfg");
					rom_buffer[MB_STATUS] = 1;
					break;
			}
		}
	}
}
