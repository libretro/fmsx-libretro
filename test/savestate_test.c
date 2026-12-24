/* Savestate regression test.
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

#define STATE_TAIL_TAG "VDPE"
#define FRAMES 24

extern unsigned char VDP[64], VDPStatus[16];
extern unsigned int SaveState(unsigned char *Buf, unsigned int MaxSize);

typedef struct
{
   const char *name;
   unsigned char op;
   unsigned char cpu; /* 1: CPU writes R#44, 2: CPU reads S#7 */
   unsigned char text; /* 80 column text with blinking, where commands do nothing */
} command_t;

static const command_t commands[] =
{
   { "SRCH", 0x60, 0, 0 }, { "LINE", 0x70, 0, 0 }, { "LMMV", 0x80, 0, 0 },
   { "LMMM", 0x90, 0, 0 }, { "LMCM", 0xA0, 2, 0 }, { "LMMC", 0xB0, 1, 0 },
   { "HMMV", 0xC0, 0, 0 }, { "HMMM", 0xD0, 0, 0 }, { "YMMM", 0xE0, 0, 0 },
   { "HMMC", 0xF0, 1, 0 }, { "text", 0xC0, 0, 1 }
};
#define COMMANDS (sizeof(commands) / sizeof(commands[0]))

static unsigned char rom[0x8000];
static unsigned pc;
static unsigned pad;
static unsigned long hash;
static unsigned frames;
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

   memset(rom, 0, sizeof(rom));
   memcpy(rom + 0x200, c->text ? text : init, sizeof(init));
   memcpy(rom + 0x300, args, sizeof(args));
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
   emit(4, 0x3E, 0x00, 0x18, 0x02);                 /* no: 192 lines */
   emit(2, 0x3E, 0x80);                             /* yes: 212      */
   emit_vdp(9);
   emit(4, 0xD9, 0x14, 0x7A, 0xD9);                 /* A = commands  */
   emit_vdp(12);
   emit(4, 0x7A, 0xAB, 0xF6, 0x08);                 /* A = (D^E)|8   */
   emit_vdp(44);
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
      var->value = strcmp(var->key, "fmsx_mode") ? NULL : "MSX2";
      return var->value != NULL;
   }
   return cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT;
}

static void video(const void *data, unsigned w, unsigned h, size_t pitch)
{
   unsigned y;
   /* The first picture after a load was drawn before it */
   if (frames++)
      for (y = 0; y < h; y++)
         mix((const char*)data + y * pitch, w * 2);
}

static size_t audio_batch(const int16_t *data, size_t n) { return n; }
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

/* Everything the next frames show and leave in VRAM */
static unsigned long play(void)
{
   frames = 0;
   hash   = 2166136261UL;
   run(FRAMES, 0);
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
   run(10, 0);

   for (point = 0; point < 8; point++)
   {
      run(1, 0);
      busy += VDPStatus[2] & 1;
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
      for (i = (int)used - 4; i > (int)used - 256; i--)
         if (!memcmp(state + i, STATE_TAIL_TAG, 4))
            break;
      if (i > (int)used - 256)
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
   check(c, "no command was running at any save", busy || c->text);

   /* A reset stops the command: the program has not started another yet */
   retro_reset();
   run(1, 0);
   for (i = 32; i < 47 && !VDP[i]; i++);
   check(c, "command runs on after a reset",
         i == 47 && !(VDPStatus[2] & 0x81));
   retro_unload_game();
   printf("%s: %u of 8 saves with the command running\n", c->name, busy);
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
   free(state);
   retro_deinit();
   remove("MSX2.ROM");
   remove("MSX2EXT.ROM");

   printf("%s\n", failures ? "FAILED" : "PASSED");
   return failures != 0;
}
