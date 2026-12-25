/* Savestate and frontend interface regression test.
 *
 * Boots a small Z80 program, generated below, in place of the system ROM. It
 * keeps one V9938 command running at all times, counts VBlank flags and sums
 * joystick reads, and feeds both into the next command, so that any state a
 * load fails to restore ends up in VRAM. Links the core's own objects; run it
 * with "make check" in this directory.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <libretro.h>
#include "MSX.h"

#define STATE_TAIL_TAG "VDPE"
#define FRAMES 24

extern WD1793 FDC;
extern YM2413_NukeYKT OPLL_NukeYKT;
extern SCC SCChip;
extern uint8_t *ROMData[];
extern void VDPOut(uint8_t R, uint8_t V);

#define LENT_PITCH 1200
#define LENT_ROWS  300

enum
{
   KIND_COMMAND = 0,
   KIND_TEXT,  /* 80 column text with blinking, where commands do nothing */
   KIND_FLIP,  /* pages alternate with the frame number */
   KIND_DISK   /* reads sectors from the disk instead */
};

typedef struct
{
   const char *name;
   unsigned char op;
   unsigned char cpu; /* 1: CPU writes R#44, 2: CPU reads S#7 */
   unsigned char kind;
} command_t;

static const command_t commands[] =
{
   { "SRCH", 0x60, 0, KIND_COMMAND }, { "LINE", 0x70, 0, KIND_COMMAND }, { "LMMV", 0x80, 0, KIND_COMMAND },
   { "LMMM", 0x90, 0, KIND_COMMAND }, { "LMCM", 0xA0, 2, KIND_COMMAND }, { "LMMC", 0xB0, 1, KIND_COMMAND },
   { "HMMV", 0xC0, 0, KIND_COMMAND }, { "HMMM", 0xD0, 0, KIND_COMMAND }, { "YMMM", 0xE0, 0, KIND_COMMAND },
   { "HMMC", 0xF0, 1, KIND_COMMAND }, { "text", 0xC0, 0, KIND_TEXT },
   { "flip", 0xC0, 0, KIND_FLIP },
   { "disk", 0x90, 0, KIND_DISK }
};
#define COMMANDS (sizeof(commands) / sizeof(commands[0]))

static unsigned char rom[0x8000];
static unsigned pc;
static unsigned pad;
static unsigned long hash;
static unsigned frames;
static int lend;
static int option_changed;
static const char *ram_pages, *ym2413_core, *hires, *video_mode;
static struct retro_system_av_info av_info;
static unsigned av_info_calls, samples;
static int peak;
static unsigned char lent[LENT_PITCH * LENT_ROWS];
static int failures;

static void emit(int n, ...)
{
   va_list ap;
   va_start(ap, n);
   while (n--)
      rom[pc++] = (unsigned char)va_arg(ap, int);
   va_end(ap);
}

/* Write A to VDP register r */
static void emit_vdp(int r)
{
   emit(6, 0xD3, 0x99, 0x3E, 0x80 | r, 0xD3, 0x99);
}

/* Read status register s to A */
static void emit_status(int s)
{
   emit(2, 0x3E, s);
   emit_vdp(15);
   emit(2, 0xDB, 0x99);
}

static int write_file(const char *name, const void *data, size_t size)
{
   FILE *f = fopen(name, "wb");
   int ok;
   if (!f)
      return 0;
   ok = fwrite(data, 1, size, f) == size;
   return !fclose(f) && ok;
}

static int build_rom(const command_t *c)
{
   static const unsigned char init[] =
   {  /* SCREEN 5, display on, 192 lines, page 0 */
      0x06, 0x80, 0x40, 0x81, 0x1F, 0x82, 0x08, 0x88, 0x00, 0x89,
      0x00, 0x8E
   };
   static const unsigned char text[] =
   {  /* TEXT 80x24, display on, blink 10 frames on, 10 off */
      0x04, 0x80, 0x50, 0x81, 0x03, 0x82, 0x2F, 0x83, 0x02, 0x84,
      0x11, 0x8D
   };
   static const unsigned char args[] =
   {  /* SX=0 SY=256 DX=0 DY=0 NX=256 NY=16 */
      0x00, 0xA0, 0x00, 0xA1, 0x00, 0xA2, 0x01, 0xA3,
      0x00, 0xA4, 0x00, 0xA5, 0x00, 0xA6, 0x00, 0xA7,
      0x00, 0xA8, 0x01, 0xA9, 0x10, 0xAA, 0x00, 0xAB,
      0x00, 0xAD
   };
   unsigned start, wait;
   int flip = c->kind == KIND_FLIP ? 0x04 : 0;

   memset(rom, 0, sizeof(rom));
   memcpy(rom + 0x200, c->kind == KIND_TEXT ? text : init, sizeof(init));
   memcpy(rom + 0x300, args, sizeof(args));
   if (c->kind == KIND_FLIP)
      rom[0x204] = 0x3F; /* show page 1 */
   rom[0x300 + sizeof(args)]     = c->op;
   rom[0x300 + sizeof(args) + 1] = 0xAE;

   pc = 0;
   emit(1, 0xF3);                                   /* DI            */
   emit(3, 0x01, 0x00, 0x20);                       /* LD BC,2000h   */
   emit(5, 0x0B, 0x78, 0xB1, 0x20, 0xFB);           /* wait 3 frames */
   emit(3, 0x21, 0x00, 0x02);                       /* LD HL,init    */
   emit(5, 0x01, 0x99, (int)sizeof(init), 0xED, 0xB3); /* OTIR       */
   emit(3, 0x11, 0x00, 0x00);                       /* LD DE,0       */
   start = pc;
   emit(6, 0x3E, 14, 0xD3, 0xA0, 0xDB, 0xA2);       /* A = joystick  */
   emit(4, 0xE6, 0x20, 0x28, 0x04);                 /* trigger B?    */
   emit(4, 0x3E, flip, 0x18, 0x02);                 /* no: 192 lines */
   emit(2, 0x3E, 0x80 | flip);                             /* yes: 212      */
   emit_vdp(9);
   emit(4, 0xD9, 0x14, 0x7A, 0xD9);                 /* A = commands  */
   emit_vdp(12);
   emit(4, 0x7A, 0xAB, 0xF6, 0x08);                 /* A = (D^E)|8   */
   emit_vdp(44);
   if (c->kind == KIND_DISK)
   {
      emit(3, 0xAF, 0xD3, 0xD1);                    /* track 0       */
      emit(4, 0x3E, 0x01, 0xD3, 0xD2);              /* sector 1      */
      emit(4, 0x3E, c->op, 0xD3, 0xD0);             /* read them all */
      wait = pc;
      emit_status(0);
      emit(4, 0x07, 0x30, 0x01, 0x14);              /* D += VBlank   */
      emit(4, 0xDB, 0xD3, 0x83, 0x5F);              /* E += data     */
      emit(3, 0xAA, 0xD3, 0x98);                    /* E^D to VRAM   */
      emit(3, 0xDB, 0xD0, 0x0F);                    /* busy to carry */
      emit(3, 0xDA, wait & 0xFF, wait >> 8);
      emit(3, 0xC3, start & 0xFF, start >> 8);
      return pc <= 0xE0
          && write_file("MSX2.ROM", rom, 0x8000)
          && write_file("MSX2EXT.ROM", rom + 0x4000, 0x4000);
   }
   emit(3, 0x21, 0x00, 0x03);                       /* LD HL,args    */
   emit(5, 0x01, 0x99, (int)sizeof(args) + 2, 0xED, 0xB3);
   wait = pc;
   emit_status(0);
   emit(4, 0x07, 0x30, 0x01, 0x14);                 /* D += VBlank   */
   emit(6, 0x3E, 14, 0xD3, 0xA0, 0xDB, 0xA2);
   emit(2, 0x83, 0x5F);                             /* E += joystick */
   if (c->cpu == 1)
      emit_vdp(44);
   else if (c->cpu == 2)
   {
      emit_status(7);
      emit(2, 0x83, 0x5F);
   }
   emit_status(2);
   emit(1, 0x0F);                                   /* CE to carry   */
   emit(3, 0xDA, wait & 0xFF, wait >> 8);
   emit(3, 0xC3, start & 0xFF, start >> 8);
   if (pc > 0xE0) /* the core patches the ROM from 0xE1 */
      return 0;

   return write_file("MSX2.ROM", rom, 0x8000)
       && write_file("MSX2EXT.ROM", rom + 0x4000, 0x4000);
}

static void mix(const void *data, size_t size)
{
   const unsigned char *p = (const unsigned char*)data;
   while (size--)
      hash = ((hash ^ *p++) * 16777619UL) & 0xFFFFFFFFUL;
}

static bool environment(unsigned cmd, void *data)
{
   if (cmd == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY)
   {
      *(const char**)data = ".";
      return true;
   }
   if (cmd == RETRO_ENVIRONMENT_GET_VARIABLE)
   {
      struct retro_variable *var = (struct retro_variable*)data;
      var->value = NULL;
      if (!strcmp(var->key, "fmsx_mode"))
         var->value = "MSX2";
      else if (!strcmp(var->key, "fmsx_phantom_disk"))
         var->value = "Yes";
      else if (!strcmp(var->key, "fmsx_ram_pages"))
         var->value = ram_pages;
      else if (!strcmp(var->key, "fmsx_ym2413_core"))
         var->value = ym2413_core;
      else if (!strcmp(var->key, "fmsx_hires"))
         var->value = hires;
      else if (!strcmp(var->key, "fmsx_video_mode"))
         var->value = video_mode;
      return var->value != NULL;
   }
   if (cmd == RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO)
   {
      av_info = *(const struct retro_system_av_info*)data;
      av_info_calls++;
      return true;
   }
   if (cmd == RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE)
   {
      *(bool*)data   = option_changed != 0;
      option_changed = 0;
      return true;
   }
   if (cmd == RETRO_ENVIRONMENT_GET_CURRENT_SOFTWARE_FRAMEBUFFER && lend)
   {
      struct retro_framebuffer *fb = (struct retro_framebuffer*)data;
      memset(lent, 0xA5, sizeof(lent));
      fb->data   = lent;
      fb->pitch  = LENT_PITCH;
      fb->format = RETRO_PIXEL_FORMAT_RGB565;
      return true;
   }
   return cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT;
}

static void video(const void *data, unsigned w, unsigned h, size_t pitch)
{
   unsigned y, x;

   frames++;
   for (y = 0; y < h; y++)
      mix((const char*)data + y * pitch, w * 2);
   if (data != lent)
      return;
   for (y = 0; y < LENT_ROWS; y++)
      for (x = y < h ? w * 2 : 0; x < LENT_PITCH; x++)
         if (lent[y * LENT_PITCH + x] != 0xA5)
         {
            printf("FAIL drawn outside of the lent buffer, row %u byte %u\n", y, x);
            failures++;
            return;
         }
}

static size_t audio_batch(const int16_t *data, size_t n)
{
   size_t i;

   mix(data, n * 2 * sizeof(*data));
   samples += (unsigned)n;
   for (i = 0; i < n * 2; i++)
      if (abs(data[i]) > peak)
         peak = abs(data[i]);
   return n;
}
static void audio(int16_t l, int16_t r) { }
static void poll(void) { }

static int16_t input(unsigned port, unsigned device, unsigned index, unsigned id)
{
   return port == 0 && device == RETRO_DEVICE_JOYPAD && ((pad >> id) & 1);
}

static void run(unsigned n, unsigned buttons)
{
   pad = buttons;
   while (n--)
      retro_run();
}

/* Give the commands that read VRAM something to read, without colour 8..15,
 * so that SRCH has to look through the whole line */
static void seed_vram(void)
{
   unsigned char *vram = (unsigned char*)
         retro_get_memory_data(RETRO_MEMORY_VIDEO_RAM);
   size_t i, size      = retro_get_memory_size(RETRO_MEMORY_VIDEO_RAM);
   for (i = 0; i < size; i++)
      vram[i] = (unsigned char)((i * 2654435761UL) >> 13) & 0x77;
}

/* Tones, noise and an envelope, FM and waveforms on every channel */
static void start_sound(void)
{
   static const unsigned char psg[14] =
   {
      0x35, 0x01, 0x4B, 0x02, 0x17, 0x03, 0x0B, 0xA0, 0x0F, 0x0C, 0x10,
      0x40, 0x03, 0x0E
   };
   int i;

   for (i = 0; i < 14; i++)
   {
      OutZ80(0xA0, (unsigned char)i);
      OutZ80(0xA1, psg[i]);
   }
   for (i = 0; i < 9; i++)
   {
      OutZ80(0x7C, (unsigned char)(0x30 + i));
      OutZ80(0x7D, 0x14);
      OutZ80(0x7C, (unsigned char)(0x10 + i));
      OutZ80(0x7D, (unsigned char)(0x51 + 13 * i));
      OutZ80(0x7C, (unsigned char)(0x20 + i));
      OutZ80(0x7D, 0x18);
   }
   for (i = 0; i < 128; i++)
      WriteSCC(&SCChip, (unsigned char)i, (unsigned char)(i * 37));
   for (i = 0; i < 5; i++)
   {
      WriteSCC(&SCChip, (unsigned char)(0x80 + 2 * i), (unsigned char)(0x33 + 41 * i));
      WriteSCC(&SCChip, (unsigned char)(0x81 + 2 * i), 1);
      WriteSCC(&SCChip, (unsigned char)(0x8A + i), 0x0F);
   }
   WriteSCC(&SCChip, 0x8F, 0x1F);
}

/* Everything the next frames show and leave in VRAM */
static unsigned long play(void)
{
   /* A frame looks the same in our buffer and in a lent one */
   lend   = !lend;
   frames = 0;
   hash   = 2166136261UL;
   run(FRAMES, 0);
   if (frames != FRAMES)
      hash = 0;
   mix(retro_get_memory_data(RETRO_MEMORY_VIDEO_RAM),
         retro_get_memory_size(RETRO_MEMORY_VIDEO_RAM));
   return hash;
}

static void check(const command_t *c, const char *what, int ok)
{
   if (!ok)
   {
      printf("FAIL %s: %s\n", c->name, what);
      failures++;
   }
}

static void test(const command_t *c, unsigned char *state, size_t size)
{
   static const unsigned lines212 = 1 << RETRO_DEVICE_ID_JOYPAD_A
                                  | 1 << RETRO_DEVICE_ID_JOYPAD_B;
   unsigned long expected;
   unsigned used, point, count, busy = 0;
   int i;

   if (!build_rom(c) || !retro_load_game(NULL))
   {
      check(c, "setup", 0);
      return;
   }
   retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
   seed_vram();
   start_sound();
   run(10, 0);
   peak = 0;
   run(1, 0);
   check(c, "no sound to test with", peak != 0);

   for (point = 0; point < 8; point++)
   {
      run(1, 0);
      busy += c->kind == KIND_DISK ? FDC.R[0] & F_BUSY : VDPStatus[2] & 1;
      memset(state, 0, size);
      check(c, "save", retro_serialize(state, size));
      used     = SaveState(state, (unsigned)size);
      expected = play();

      check(c, "load", retro_unserialize(state, size));
      check(c, "replay differs", play() == expected);

      run(7, 1 << RETRO_DEVICE_ID_JOYPAD_UP);
      retro_unserialize(state, size);
      check(c, "replay differs after other input", play() == expected);

      run(7, lines212);
      retro_unserialize(state, size);
      check(c, "replay differs after another screen height",
            play() == expected);

      retro_reset();
      run(1, 0);
      retro_unserialize(state, size);
      check(c, "replay differs after a reset", play() == expected);

      /* A state without the tail: the program must not wait for ever */
      for (i = (int)used - 4; i > (int)used - 4096; i--)
         if (!memcmp(state + i, STATE_TAIL_TAG, 4))
            break;
      if (i > (int)used - 4096)
      {
         memset(state + i, 0, used - i);
         retro_unserialize(state, size);
         count = VDP[12];
         run(FRAMES, 0);
         check(c, "old state hangs", count != VDP[12]);
      }
      else
         check(c, "no command engine state", 0);
      retro_serialize(state, size);
   }
   check(c, "no command was running at any save", busy || c->kind == KIND_TEXT);

   /* A reset stops the command and the sound: the program has not started
    * another yet */
   retro_reset();
   peak = 0;
   run(1, 0);
   check(c, "sound plays on after a reset", peak == 0);
   for (i = 32; i < 47 && !VDP[i]; i++);
   check(c, "command runs on after a reset",
         i == 47 && !(VDPStatus[2] & 0x81) && !(FDC.R[0] & F_BUSY));
   retro_unload_game();
   printf("%s: %u of 8 saves with the command running\n", c->name, busy);
}

static unsigned char read_joystick(void)
{
   OutZ80(0xA0, 14);
   return InZ80(0xA2);
}

/* Options that decide how the machine is built change with the next content */
static void test_options(unsigned char *state, size_t size)
{
   static const command_t c = { "options", 0xC0, 0, KIND_COMMAND };
   size_t ram;
   unsigned char released;

   if (!build_rom(&c) || !retro_load_game(NULL))
   {
      check(&c, "setup", 0);
      return;
   }
   retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
   run(2, 0);
   ram            = retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
   ram_pages      = "4MB";
   option_changed = 1;
   run(2, 0);
   released = read_joystick();
   run(2, 1 << RETRO_DEVICE_ID_JOYPAD_UP);
   check(&c, "joystick is gone", read_joystick() != released);
   check(&c, "RAM size changed without the RAM",
         retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) == ram);
   if (retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) == ram)
      check(&c, "save", retro_serialize(state, size));
   ram_pages = NULL;
   retro_unload_game();
}

/* The frontend is told when the frame rate changes, and nothing else */
static void test_rate(void)
{
   static const command_t c = { "rate", 0xC0, 0, KIND_COMMAND };
   struct retro_system_av_info info;

   if (!build_rom(&c) || !retro_load_game(NULL))
   {
      check(&c, "setup", 0);
      return;
   }
   retro_get_system_av_info(&info);
   av_info_calls = 0;
   run(3, 0);
   check(&c, "told of no change", av_info_calls == 0);
   video_mode     = "PAL";
   option_changed = 1;
   samples        = 0;
   run(1, 0);
   check(&c, "not told of 50 Hz", av_info_calls == 1 && av_info.timing.fps == 50.0);
   check(&c, "not a 50 Hz frame of sound", samples == info.timing.sample_rate / 50);
   check(&c, "size changed with the rate",
         !memcmp(&av_info.geometry, &info.geometry, sizeof(info.geometry)));
   run(3, 0);
   check(&c, "told more than once", av_info_calls == 1);
   video_mode = NULL;
   retro_unload_game();
}

/* The machine starts without what the previous content plugged in */
static void test_content(void)
{
   static const command_t c = { "content", 0xC0, 0, KIND_COMMAND };
   static unsigned char cart[0x4000];
   struct retro_game_info info;

   memset(&info, 0, sizeof(info));
   cart[0] = 'A';
   cart[1] = 'B';
   if (!build_rom(&c) || !write_file("test.rom", cart, sizeof(cart))
         || !write_file("test.cas", cart, 0x100))
   {
      check(&c, "setup", 0);
      return;
   }
   info.path = "test.rom";
   if (retro_load_game(&info))
   {
      check(&c, "cartridge not loaded", ROMData[0] != NULL);
      retro_unload_game();
   }
   info.path = "test.cas";
   if (retro_load_game(&info))
   {
      check(&c, "cartridge of the previous content", ROMData[0] == NULL);
      retro_unload_game();
   }
   remove("test.rom");
   remove("test.cas");
}

/* A state is for any session: it holds no addresses of this one */
static void test_opll(unsigned char *state, size_t size)
{
   static const command_t c = { "OPLL", 0xC0, 0, KIND_COMMAND };
   const void *patches;
   unsigned used, i;

   ym2413_core = "NukeYKT";
   if (!build_rom(&c) || !retro_load_game(NULL))
   {
      check(&c, "setup", 0);
      return;
   }
   run(4, 0);
   memset(state, 0, size);
   used    = SaveState(state, (unsigned)size);
   patches = OPLL_NukeYKT.opll.patchrom;
   for (i = 0; i + sizeof(patches) <= used; i++)
      if (!memcmp(state + i, &patches, sizeof(patches)))
         break;
   check(&c, "address in the state", i + sizeof(patches) > used);
   check(&c, "load", retro_unserialize(state, size));
   check(&c, "patches lost", OPLL_NukeYKT.opll.patchrom == patches);
   if (OPLL_NukeYKT.opll.patchrom == patches)
      run(4, 0);
   ym2413_core = NULL;
   retro_unload_game();
}

/* The largest picture: 512 pixels wide, interlaced, moved down */
static void test_hires(void)
{
   static const command_t c = { "hires", 0xC0, 0, KIND_COMMAND };
   static const char *const modes[] = { "Interlaced", "Progressive" };
   unsigned i;

   for (i = 0; i < 2; i++)
   {
      hires = modes[i];
      if (!build_rom(&c) || !retro_load_game(NULL))
      {
         check(&c, "setup", 0);
         return;
      }
      run(6, 0);
      VDPOut(0, 0x0A);
      VDPOut(18, 0x80);
      frames = 0;
      VDPOut(9, 0x88);
      run(1, 0);
      VDPOut(9, 0x08);
      run(1, 0);
      check(&c, "not a frame per run", frames == 2);
      retro_unload_game();
   }
   hires = NULL;
}

int main(void)
{
   unsigned i;
   size_t size;
   unsigned char *state;

   retro_set_environment(environment);
   retro_set_video_refresh(video);
   retro_set_audio_sample(audio);
   retro_set_audio_sample_batch(audio_batch);
   retro_set_input_poll(poll);
   retro_set_input_state(input);
   retro_init();

   size  = retro_serialize_size();
   state = (unsigned char*)malloc(size);
   if (!state)
      return 1;
   for (i = 0; i < COMMANDS; i++)
      test(&commands[i], state, size);
   test_options(state, size);
   test_opll(state, size);
   test_hires();
   test_rate();
   test_content();
   free(state);
   retro_deinit();
   remove("MSX2.ROM");
   remove("MSX2EXT.ROM");

   printf("%s\n", failures ? "FAILED" : "PASSED");
   return failures != 0;
}
