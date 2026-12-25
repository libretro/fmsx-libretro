/** fMSX: portable MSX emulator ******************************/
/**                                                         **/
/**                           Wide.h                        **/
/**                                                         **/
/** This file contains wide (512pix) screen refresh drivers **/
/** common for X11, VGA, and other "chunky" bitmapped video **/
/** implementations. It also includes dummy sound drivers   **/
/** for fMSX.                                               **/
/**                                                         **/
/** Copyright (C) Marat Fayzullin 1994-2021                 **/
/**     You are not allowed to distribute this software     **/
/**     commercially. Please, notify me, if you make any    **/
/**     changes to this file.                               **/
/*************************************************************/
#ifndef NARROW

#define ClearLine512(P,C)     FillLine(P,C,512)
#define RefreshBorder512(Y,C) DrawBorder(Y,C,1)

/** RefreshScr6() ********************************************/
/** Function to be called to update SCREEN 6.               **/
/*************************************************************/
void RefreshLine6(uint8_t Y)
{
  uint8_t X,*T,*R,C;
  uint32_t ZBuf[80];
  uint16_t *P=RefreshBorder512(Y,XPal[BGColor&0x03]);
  if(!P) return;

  if(!ScreenON) ClearLine512(P,XPal[BGColor&0x03]);
  else
  {
    LastScanline = Y + FirstLine;
    ColorSprites(Y,(uint8_t *)ZBuf);
    R=(uint8_t *)ZBuf+32;
    T=ChrTab+(((int)(Y+VScroll)<<7)&ChrTabM&0x7FFF);
    if (FlipEvenOdd && OddPage && VRAM<=T-0x8000) T-=0x8000;

    for(X=0;X<32;X++,R+=8,P+=16,T+=4)
      if(!SPRITES8(R))
      {
        P[0]=XPal[T[0]>>6];
        P[1]=XPal[(T[0]>>4)&0x03];
        P[2]=XPal[(T[0]>>2)&0x03];
        P[3]=XPal[T[0]&0x03];
        P[4]=XPal[T[1]>>6];
        P[5]=XPal[(T[1]>>4)&0x03];
        P[6]=XPal[(T[1]>>2)&0x03];
        P[7]=XPal[T[1]&0x03];
        P[8]=XPal[T[2]>>6];
        P[9]=XPal[(T[2]>>4)&0x03];
        P[10]=XPal[(T[2]>>2)&0x03];
        P[11]=XPal[T[2]&0x03];
        P[12]=XPal[T[3]>>6];
        P[13]=XPal[(T[3]>>4)&0x03];
        P[14]=XPal[(T[3]>>2)&0x03];
        P[15]=XPal[T[3]&0x03];
      }
      else
      {
        C=R[0];P[0]=XPal[C? C:T[0]>>6];P[1]=XPal[C? C:(T[0]>>4)&0x03];
        C=R[1];P[2]=XPal[C? C:(T[0]>>2)&0x03];P[3]=XPal[C? C:T[0]&0x03];
        C=R[2];P[4]=XPal[C? C:T[1]>>6];P[5]=XPal[C? C:(T[1]>>4)&0x03];
        C=R[3];P[6]=XPal[C? C:(T[1]>>2)&0x03];P[7]=XPal[C? C:T[1]&0x03];
        C=R[4];P[8]=XPal[C? C:T[2]>>6];P[9]=XPal[C? C:(T[2]>>4)&0x03];
        C=R[5];P[10]=XPal[C? C:(T[2]>>2)&0x03];P[11]=XPal[C? C:T[2]&0x03];
        C=R[6];P[12]=XPal[C? C:T[3]>>6];P[13]=XPal[C? C:(T[3]>>4)&0x03];
        C=R[7];P[14]=XPal[C? C:(T[3]>>2)&0x03];P[15]=XPal[C? C:T[3]&0x03];
      }
  }
}
  
/** RefreshScr7() ********************************************/
/** Function to be called to update SCREEN 7.               **/
/*************************************************************/
void RefreshLine7(uint8_t Y)
{
  uint8_t C,X,*T,*R;
  uint32_t ZBuf[80];
  uint16_t *P=RefreshBorder512(Y,XPal[BGColor]);
  if(!P) return;

  if(!ScreenON) ClearLine512(P,XPal[BGColor]);
  else
  {
    LastScanline = Y + FirstLine;
    ColorSprites(Y,(uint8_t *)ZBuf);
    R=(uint8_t *)ZBuf+32;
    T=ChrTab+(((int)(Y+VScroll)<<8)&ChrTabM&0xFFFF);
    if (FlipEvenOdd && OddPage && VRAM<=T-0x10000) T-=0x10000;

    for(X=0;X<32;X++,R+=8,P+=16,T+=8)
      if(!SPRITES8(R))
      {
        P[0]=XPal[T[0]>>4];
        P[1]=XPal[T[0]&0x0F];
        P[2]=XPal[T[1]>>4];
        P[3]=XPal[T[1]&0x0F];
        P[4]=XPal[T[2]>>4];
        P[5]=XPal[T[2]&0x0F];
        P[6]=XPal[T[3]>>4];
        P[7]=XPal[T[3]&0x0F];
        P[8]=XPal[T[4]>>4];
        P[9]=XPal[T[4]&0x0F];
        P[10]=XPal[T[5]>>4];
        P[11]=XPal[T[5]&0x0F];
        P[12]=XPal[T[6]>>4];
        P[13]=XPal[T[6]&0x0F];
        P[14]=XPal[T[7]>>4];
        P[15]=XPal[T[7]&0x0F];
      }
      else
      {
        C=R[0];P[0]=XPal[C? C:T[0]>>4];P[1]=XPal[C? C:T[0]&0x0F];
        C=R[1];P[2]=XPal[C? C:T[1]>>4];P[3]=XPal[C? C:T[1]&0x0F];
        C=R[2];P[4]=XPal[C? C:T[2]>>4];P[5]=XPal[C? C:T[2]&0x0F];
        C=R[3];P[6]=XPal[C? C:T[3]>>4];P[7]=XPal[C? C:T[3]&0x0F];
        C=R[4];P[8]=XPal[C? C:T[4]>>4];P[9]=XPal[C? C:T[4]&0x0F];
        C=R[5];P[10]=XPal[C? C:T[5]>>4];P[11]=XPal[C? C:T[5]&0x0F];
        C=R[6];P[12]=XPal[C? C:T[6]>>4];P[13]=XPal[C? C:T[6]&0x0F];
        C=R[7];P[14]=XPal[C? C:T[7]>>4];P[15]=XPal[C? C:T[7]&0x0F];
      }
  }
}

/** RefreshTx80() ********************************************/
/** Function to be called to update TEXT80.                 **/
/*************************************************************/
void RefreshLineTx80(uint8_t Y)
{
  uint16_t FC;
  uint8_t X,M,*T,*C,*G;
  uint16_t BC=XPal[BGColor];
  uint16_t *P=RefreshBorder512(Y,BC);
  if(!P) return;

  if(!ScreenON) ClearLine512(P,BC);
  else
  {
    LastScanline = Y + FirstLine;
    G=(FontBuf&&(Mode&MSX_FIXEDFONT)? FontBuf:ChrGen)+(Y&0x07);
    T=ChrTab+((80*(Y>>3))&ChrTabM);
    C=ColTab+((10*(Y>>3))&ColTabM);

    P[0]=P[1]=P[2]=P[3]=P[4]=P[5]=P[6]=P[7]=P[8]=
    P[9]=P[10]=P[11]=P[12]=P[13]=P[14]=P[15]=
    P[16]=P[17]=XPal[BGColor];
    P+=18;

    for(X=M=0;X<80;X++,T++,P+=6)
    {
      if(!(X&0x07)) M=*C++;
      if(M&0x80) { FC=XPal[XFGColor];BC=XPal[XBGColor]; }
      else       { FC=XPal[FGColor];BC=XPal[BGColor]; }
      M<<=1;
      Y=*(G+((int)*T<<3));
      P[0]=Y&0x80? FC:BC;
      P[1]=Y&0x40? FC:BC;
      P[2]=Y&0x20? FC:BC;
      P[3]=Y&0x10? FC:BC;
      P[4]=Y&0x08? FC:BC;
      P[5]=Y&0x04? FC:BC;
    }

    P[0]=P[1]=P[2]=P[3]=P[4]=P[5]=P[6]=P[7]=P[8]=
    P[9]=P[10]=P[11]=P[12]=P[13]=XPal[BGColor];
  }
}

#endif /* !NARROW */
