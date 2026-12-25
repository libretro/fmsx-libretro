/** EMULib Emulation Library *********************************/
/**                                                         **/
/**                          Sound.c                        **/
/**                                                         **/
/** This file file implements core part of the sound API.   **/
/** See Sound.h for declarations.                           **/
/**                                                         **/
/** Copyright (C) Marat Fayzullin 1996-2021                 **/
/**     You are not allowed to distribute this software     **/
/**     commercially. Please, notify me, if you make any    **/
/**     changes to this file.                               **/
/*************************************************************/
#include "Sound.h"
#include "MSX.h"

#include "../NukeYKT/WrapNukeYKT.h"

#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#else
#include <unistd.h>
#endif

static struct
{
  int Type;                       /* Channel type (SND_*)             */
  int Freq;                       /* Channel frequency (Hz)           */
  int Volume;                     /* Channel volume (0..255)          */

  const signed char *Data;        /* Wave data (-128..127 each)       */
  int Length;                     /* Wave length in Data              */
  int Rate;                       /* Wave playback rate (or 0Hz)      */
  int Pos;                        /* Wave current position in Data    */  

  int Count;                      /* Phase counter                    */
} WaveCH[SND_CHANNELS] =
{
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 },
  { SND_MELODIC,0,0,0,0,0,0,0 }
};

/** RenderAudio() Variables *******************************************/
static int SndRate    = 0;        /* Sound rate (0=Off)               */
static int NoiseGen   = 0x10000;  /* Noise generator seed             */
static int NoiseOut   = 16;       /* NoiseGen bit used for output     */
static int NoiseXor   = 14;       /* NoiseGen bit used for XORing     */
int MasterSwitch      = 0xFFFF;   /* Switches to turn channels on/off */
int MasterVolume      = 192;      /* Master volume                    */


extern YM2413_NukeYKT OPLL_NukeYKT;
extern YM2413 OPLL;

/** Sound() **************************************************/
/** Generate sound of given frequency (Hz) and volume       **/
/** (0..255) via given channel. Setting Freq=0 or Volume=0  **/
/** turns sound off.                                        **/
/*************************************************************/
void Sound(int Channel,int Freq,int Volume)
{
  /* All parameters have to be valid */
  if((Channel<0)||(Channel>=SND_CHANNELS)) return;
  Freq   = Freq<0? 0:Freq;
  Volume = Volume<0? 0:Volume>255? 255:Volume;

  /* Modify channel parameters */ 
  WaveCH[Channel].Volume = Volume;
  WaveCH[Channel].Freq   = Freq;

  /* When disabling sound, reset waveform */
  if(!Freq||!Volume)
  {
    WaveCH[Channel].Pos    = 0;
    WaveCH[Channel].Count  = 0;
  }
}

/** SetSound() ***********************************************/
/** Set sound type at a given channel.                      **/
/*************************************************************/
void SetSound(int Channel,int Type)
{
  /* Channel has to be valid */
  if((Channel<0)||(Channel>=SND_CHANNELS)) return;

  /* Set wave channel type */
  WaveCH[Channel].Type = Type;
}

/** SetChannels() ********************************************/
/** Set master volume (0..255) and switch channels on/off.  **/
/** Each channel N has corresponding bit 2^N in Switch. Set **/
/** or reset this bit to turn the channel on or off.        **/ 
/*************************************************************/
void SetChannels(int Volume,int Switch)
{
  /* Volume has to be valid */
  Volume = Volume<0? 0:Volume>255? 255:Volume;

  /* Modify wave master settings */ 
  MasterVolume = Volume;
  MasterSwitch = Switch&((1<<SND_CHANNELS)-1);
}

/** SetNoise() ***********************************************/
/** Initialize random noise generator to the given Seed and **/
/** then take random output from OUTBit and XOR it with     **/
/** XORBit.                                                 **/
/*************************************************************/
void SetNoise(int Seed,int OUTBit,int XORBit)
{
  NoiseGen = Seed;
  NoiseOut = OUTBit;
  NoiseXor = XORBit;
}

/** SetWave() ************************************************/
/** Set waveform for a given channel. The channel will be   **/
/** marked with sound type SND_WAVE. Set Rate=0 if you want **/
/** waveform to be an instrument or set it to the waveform  **/
/** own playback rate.                                      **/
/*************************************************************/
void SetWave(int Channel,const signed char *Data,int Length,int Rate)
{
  /* Channel and waveform length have to be valid */
  if((Channel<0)||(Channel>=SND_CHANNELS)||(Length<=0)) return;

  /* Set wave channel parameters */
  WaveCH[Channel].Type   = SND_WAVE;
  WaveCH[Channel].Length = Length;
  WaveCH[Channel].Rate   = Rate;
  WaveCH[Channel].Pos    = Length? WaveCH[Channel].Pos%Length:0;
  WaveCH[Channel].Count  = 0;
  WaveCH[Channel].Data   = Data;
}

/** SaveSound() **********************************************/
/** Save the state of all channels to a buffer. Returns the **/
/** size used, or 0 if it does not fit.                     **/
/*************************************************************/
#define CHANNEL_STATE 7
#define SOUND_STATE   (SND_CHANNELS*CHANNEL_STATE+1)

unsigned int SaveSound(uint8_t *Buf,unsigned int MaxSize)
{
  int32_t State[SOUND_STATE],*S;
  int J;

  if(sizeof(State)>MaxSize) return(0);

  for(J=0,S=State;J<SND_CHANNELS;++J)
  {
    *S++ = WaveCH[J].Type;
    *S++ = WaveCH[J].Freq;
    *S++ = WaveCH[J].Volume;
    *S++ = WaveCH[J].Length;
    *S++ = WaveCH[J].Rate;
    *S++ = WaveCH[J].Pos;
    *S++ = WaveCH[J].Count;
  }
  *S = NoiseGen;

  memcpy(Buf,State,sizeof(State));
  return(sizeof(State));
}

/** LoadSound() **********************************************/
/** Restore a SaveSound() buffer. Channels from FirstWave   **/
/** on may play Waves of Length samples, which follow each  **/
/** other in channel order. Returns the size read, or 0     **/
/** (nothing changed) if the buffer is short.               **/
/*************************************************************/
unsigned int LoadSound(const uint8_t *Buf,unsigned int MaxSize,
                       const signed char *Waves,int Length,
                       int FirstWave,int NumWaves)
{
  int32_t State[SOUND_STATE];
  const int32_t *S;
  int J;

  if(sizeof(State)>MaxSize) return(0);
  memcpy(State,Buf,sizeof(State));

  for(J=0,S=State;J<SND_CHANNELS;++J,S+=CHANNEL_STATE)
  {
    WaveCH[J].Type   = S[0];
    WaveCH[J].Freq   = S[1]<0? 0:S[1];
    WaveCH[J].Volume = S[2]<0? 0:S[2]>255? 255:S[2];
    WaveCH[J].Length = 0;
    WaveCH[J].Rate   = S[4]<0? 0:S[4];
    WaveCH[J].Pos    = 0;
    WaveCH[J].Count  = S[6]<0? 0:S[6];
    if(S[0]==SND_WAVE)
    {
      /* Without a waveform there is nothing to play */
      if((S[3]!=Length)||(J<FirstWave)||(J>=FirstWave+NumWaves)) continue;
      WaveCH[J].Data   = Waves+(J-FirstWave)*Length;
      WaveCH[J].Length = Length;
      WaveCH[J].Pos    = (S[5]<0)||(S[5]>=Length)? 0:S[5];
    }
  }
  NoiseGen = *S;

  return(sizeof(State));
}

/** InitSound() **********************************************/
/** Initialize RenderSound() with given parameters.         **/
/*************************************************************/
unsigned int InitSound(unsigned int Rate)
{
  int I;

  /* Initialize internal variables (keeping MasterVolume/MasterSwitch!) */
  SndRate  = 0;

  /* Reset sound parameters */
  for(I=0;I<SND_CHANNELS;I++)
  {
    /* NOTICE: Preserving Type value! */
    WaveCH[I].Count  = 0;
    WaveCH[I].Volume = 0;
    WaveCH[I].Freq   = 0;
  }

  /* Rate=0 means silence */
  if(!Rate) { SndRate=0;return(0); }

  /* Done */
  SetChannels(MasterVolume,MasterSwitch);
  return(SndRate=Rate);
}

/** RenderAudio() ********************************************/
/** Render given number of melodic sound samples into an    **/
/** integer buffer for mixing.                              **/
/*************************************************************/
static void RenderAudio(int *Wave,unsigned int Samples)
{
  int J,K,L1,L2,V,A1;
  unsigned int I;
  const signed char *Data;
  int Length;
  int Gen;
  const int Out = NoiseOut,Xor = NoiseXor;
#ifdef WAVE_INTERPOLATION
  /* Keep GCC happy about variable initialization */
  int A2 = 0;
  int L  = 0;
  int N  = 0;
#endif

  /* Waveform generator */
  for(J=0;J<SND_CHANNELS;J++)
    if(WaveCH[J].Freq&&(V=WaveCH[J].Volume)&&(MasterSwitch&(1<<J)))
      switch(WaveCH[J].Type)
      {
        case SND_WAVE: /* Custom Waveform */
          /* Waveform data must have correct length! */
          if(WaveCH[J].Length<=0) break;
          /* Start counting */
          K  = WaveCH[J].Rate>0?
               (SndRate<<15)/WaveCH[J].Freq/WaveCH[J].Rate
             : (SndRate<<15)/WaveCH[J].Freq/WaveCH[J].Length;
          /* Do not allow high frequencies (GBC Frogger) */
          if(K<0x8000) break;
          Data   = WaveCH[J].Data;
          Length = WaveCH[J].Length;
          L1 = WaveCH[J].Pos%Length;
          L2 = WaveCH[J].Count;
          A1 = Data[L1]*V;
#if !defined(WAVE_INTERPOLATION)
          /* Add waveform to the buffer */
          for(I=0;I<Samples;I++)
          {
            /* If next step... */
            if(L2>=K)
            {
              L1 = (L1+L2/K)%Length;
              A1 = Data[L1]*V;
              L2 = L2%K;
            }
            /* Output waveform */
            Wave[I]+=A1;
            /* Next waveform step */
            L2+=0x8000;
          }
#else /* WAVE_INTERPOLATION */
          /* If expecting interpolation... */
          if(L2<K)
          {
            /* Compute interpolation parameters */
            A2 = WaveCH[J].Data[(L1+1)%WaveCH[J].Length]*V;
            L  = (L2>>15)+1;
            N  = ((K-(L2&0x7FFF))>>15)+1;
          }
          /* Add waveform to the buffer */
          for(I=0;I<Samples;I++)
            if(L2<K)
            {
              /* Interpolate linearly */
              Wave[I]+=A1+L*(A2-A1)/N;
              /* Next waveform step */
              L2+=0x8000;
              /* Next interpolation step */
              L++;
            }
            else
            {
              L1 = (L1+L2/K)%WaveCH[J].Length;
              L2 = (L2%K)+0x8000;
              A1 = WaveCH[J].Data[L1]*V;
              Wave[I]+=A1;
              /* If expecting interpolation... */
              if(L2<K)
              {
                /* Compute interpolation parameters */
                A2 = WaveCH[J].Data[(L1+1)%WaveCH[J].Length]*V;
                L  = 1;
                N  = ((K-L2)>>15)+1;
              }
            }
#endif /* WAVE_INTERPOLATION */
          /* End counting */
          WaveCH[J].Pos   = L1;
          WaveCH[J].Count = L2;
          break;

        case SND_NOISE: /* White Noise */
          /* For high frequencies, recompute volume */
          if(WaveCH[J].Freq<SndRate)
            K=((unsigned int)WaveCH[J].Freq<<16)/SndRate;
          else
          {
            V = V*SndRate/WaveCH[J].Freq;
            K = 0x10000;
          }
          L1=WaveCH[J].Count;
          Gen=NoiseGen;
          for(I=0;I<Samples;I++)
          {
            /* Use Out bit for output */
            Wave[I]+=((Gen>>Out)&1? 127:-128)*V;
            L1+=K;
            if(L1&0xFFFF0000)
            {
              /* XOR Out and NoiseXOR bits and feed them back */
              Gen=
                (((Gen>>Out)^(Gen>>Xor))&1)
              | ((Gen<<1)&((2<<Out)-1));
              L1&=0xFFFF;
            }
          }
          NoiseGen=Gen;
          WaveCH[J].Count=L1;
          break;

        case SND_MELODIC:  /* Melodic Sound   */
        case SND_TRIANGLE: /* Triangular Wave */
        default:           /* Default Sound   */
          /* Do not allow frequencies that are too high */
          if(WaveCH[J].Freq>=SndRate/2) break;
          K=0x10000*WaveCH[J].Freq/SndRate;
          L1=WaveCH[J].Count;
#if !defined(SLOW_MELODIC_AUDIO)
          for(I=0;I<Samples;I++,L1+=K)
            Wave[I]+=((L1-K)^(L1+K))&0x8000? 0:(L1&0x8000? 127:-128)*V;
#else /* SLOW_MELODIC_AUDIO */
          for(I=0;I<Samples;I++,L1+=K)
          {
            L2 = L1+K;
            A1 = L1&0x8000? 127:-128;
            if((L1^L2)&0x8000)
              A1=A1*(0x8000-(L1&0x7FFF)-(L2&0x7FFF))/K;
            Wave[I]+=A1*V;
          }
#endif /* SLOW_MELODIC_AUDIO */
          WaveCH[J].Count=L1&0xFFFF;
          break;
      }
}

/** RenderAndPlayAudio() *************************************/
/** Render and play a given number of samples. Returns the  **/
/** number of samples actually played.                      **/
/*************************************************************/
unsigned int RenderAndPlayAudio(unsigned int Samples)
{
  /* Holds the mix, then the same samples as 16bit stereo in place */
  static int Buf[AUDIO_BUFFER_SIZE];
  unsigned int J,I,K,idx;
  float ResampleRate,R,frac;
  int D;

  /* Exit if wave sound not initialized */
  if(SndRate<8192) return(0);

  /* silence fMSX FM-PAC if NukeYKT is active */
  if(OPTION(MSX_NUKEYKT))
  {
    for(K=0;K<YM2413_CHANNELS;K++)
      Sound(K+OPLL.First,0,0);
    OPLL.Changed=0;
  }

  Samples = Samples<AUDIO_BUFFER_SIZE? Samples:AUDIO_BUFFER_SIZE;
  memset(Buf,0,Samples*sizeof(Buf[0]));

  /* The noise channels share one generator and take turns with */
  /* it every 256 samples                                       */
  for(I=0;I<Samples;I+=J)
  {
    J = Samples-I<256? Samples-I:256;
    RenderAudio(Buf+I,J);
  }

  /*
   * Merge in YM2413 NukeYKT using simplistic linear resampler.
   * Max input range slightly outside [-1024,+1023], output [-32768,+32767] or 16b signed after amplification by 32.
   * BUT matching it to PSG volume (by hand) requires a further amplification by 4.
   * That's still a factor 4-8 less loud than fMSX's FM-PAC volume.
   */
  if(OPTION(MSX_NUKEYKT))
  {
    const int16_t *S = OPLL_NukeYKT.samples;

    ResampleRate = (float)OPLL_NukeYKT.sample_write_index/Samples;
    for(I=0,R=0.0;I<Samples;I++,R+=ResampleRate)
    {
      idx=(unsigned int)R;
      frac=R-idx;
      Buf[I]+=(int)(.5+128.0*(S[idx]*(1.0-frac) + S[idx+1]*frac));
    }
  }

  /* Both halves of a stereo frame are the same, in either byte order */
  for(I=0;I<Samples;I++)
  {
    D      = (Buf[I]*MasterVolume)>>8;
    D      = D>32767? 32767:D<-32768? -32768:D;
    Buf[I] = (int)((unsigned int)(D&0xFFFF)*0x10001U);
  }
  I = WriteAudio((const int16_t *)Buf,Samples);

  /* move last sample to beginning (for linear resampler) and signal a buffer refill */
  if (OPLL_NukeYKT.sample_write_index>0)
    OPLL_NukeYKT.samples[0]=OPLL_NukeYKT.samples[OPLL_NukeYKT.sample_write_index-1];
  OPLL_NukeYKT.sample_write_index=1;

  /* Return number of samples rendered */
  return I;
}
