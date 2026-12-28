#include <Arduino.h>
#include <InputTDM.h>
#ifdef __IMXRT1062__
#include <utility/imxrt_hw.h>   // set_audioClock on T4.x
#endif

#if defined(KINETISK) || defined(__IMXRT1062__)

// DMA buffer:
#define TDM_FRAME_SIZE_16BIT  16
#define TDM_FRAME_SIZE_32BIT  8
#define TDM_FRAMES  512
union DMABuffer_t {
  uint16_t Buffer16Bit[2][TDM_FRAMES*TDM_FRAME_SIZE_16BIT];
  uint32_t Buffer32Bit[2][TDM_FRAMES*TDM_FRAME_SIZE_32BIT];
};
static DMAMEM __attribute__((aligned(32))) DMABuffer_t TDMDMA;

DMAChannel InputTDM::DMA[2];

InputTDM *InputTDM::TDM = 0;


InputTDM::InputTDM(volatile sample_t *buffer, size_t nbuffer) :
  Input(buffer, nbuffer, TDM_FRAME_SIZE_32BIT*TDM_FRAMES/2),
  DownSample(1),
  NReverse(1),
  NRoll(0),
  UseMCLK(true),
  SRE(0),
  Speed(2),
  DSE(6) {
  TDM = this;
  setSource(SINGLE_ENDED);
  setDataResolution(16);
  Bits = 32;
  Rate = 0;
  NChannels = 0;
  Channels[0] = '\0';
  for (uint8_t bus=0; bus<2; bus++) {
    NChans[bus] = 0;
    DataPins[bus] = 0;
    NDataPins[bus] = 0;
    DMACounter[bus] = 0;
    DataHead[bus] = 0;
    for (uint8_t c=0; c<MaxChanMap; c++) {
      ChanStrs[bus][c] = 0;
      ChanPins[bus][c] = DATA_A;
      ChanChips[bus][c] = 0;
      ChanMap[bus][c] = c;
      UserChanMap[bus][c] = 0xff;
    }
  }
  TDMUse = 0;
  setGain(1000.0);
  setUnit("mV");
}


void InputTDM::setResolution(uint8_t bits) {
  if (bits == 32) {
    Bits = 32;
    setDMABufferSize(TDM_FRAME_SIZE_32BIT*TDM_FRAMES/2);
  }
  else if (bits == 16) {
    Bits = 16;
    setDMABufferSize(TDM_FRAME_SIZE_16BIT*TDM_FRAMES/2);
  }
  else {
    Serial.printf("InputTDM::setResolution() -> resolution of %ubits not supported.\n", bits);
    Bits = 0;
  }
}


void InputTDM::downSample(uint8_t n) {
  if (n < 1)
    n = 1;
  DownSample = n;
}

  
void InputTDM::setNChannels(uint8_t nchannels) {
  setNChannels(TDM1, DATA_A, nchannels);
}

  
void InputTDM::setNChannels(TDM_BUS bus, TDM_DATA pin, uint8_t nchannels) {
  if (nchannels > 256/Bits) {
    Serial.printf("InputTDM::addNChannels() -> too many channels=%u on TDM bus %u at data pin %u.\n", nchannels, bus, pin);
    nchannels = 0;
  }
  if (nchannels == 0) {
    NChans[bus] = 0;
    DataPins[bus] = 0;
    NDataPins[bus] = 0;
    TDMUse &= ~(1 << bus);
  }
  else {
    NChans[bus] = nchannels;
    DataPins[bus] = 1 << pin;
    NDataPins[bus] = 1;
    TDMUse |= (1 << bus);
  }
  NChannels = 0;
  for (uint8_t bus=0; bus<2; bus++)
    NChannels += NChans[bus];
}

  
void InputTDM::addNChannels(TDM_BUS bus, TDM_DATA pin, uint8_t nchannels,
			    const char *chan_strs[]) {
  uint8_t pin_mask = 1 << pin;
  uint8_t npins = NDataPins[bus];
  if ((DataPins[bus] & pin_mask) == 0)
    npins++;
  if (NChans[bus] + nchannels > npins*256/Bits) {
    Serial.printf("InputTDM::addNChannels() -> too many channels=%u on TDM bus %u at data pin %u.\n", nchannels, bus, pin);
    nchannels = 0;
  }
  if (nchannels == 0)
    return;
  uint8_t chip = NChans[bus] > 0 && ChanPins[bus][NChans[bus] - 1] == pin? ChanChips[bus][NChans[bus] - 1] + 1 : 0;
  for (uint8_t c=0; c<nchannels; c++) {
    ChanStrs[bus][NChans[bus]] = chan_strs[c];
    ChanPins[bus][NChans[bus]] = pin;
    ChanChips[bus][NChans[bus]] = chip;
    NChans[bus]++;
  }
  DataPins[bus] |= pin_mask;
  NDataPins[bus] = npins;
  NChannels += nchannels;
  TDMUse |= (1 << bus);
}


void InputTDM::channelsStr(char *chans, size_t nchans) const {
  if (strlen(Channels) >= nchans)
    Serial.printf("ERROR in InputTDM::channelsStr(): strlen of Channels (%d) too large for %d characters!\n", strlen(Channels), nchans);
  strncpy(chans, Channels, nchans);
  chans[nchans - 1] = '\0';
}

  
void InputTDM::setChannelsStr(const char *cs) {
  if (strlen(cs) >= MaxChannelStr)
    Serial.printf("ERROR in InputTDM::setChannelsStr(): strlen of cs (%d) too large for %d characters!\n", strlen(cs), MaxChannelStr);
  strncpy(Channels, cs, MaxChannelStr);
  Channels[MaxChannelStr - 1] = '\0';
}


void InputTDM::clearChannels(TDM_BUS bus) {
  NChans[bus] = 0;
  DataPins[bus] = 0;
  NDataPins[bus] = 0;
  TDMUse &= ~(1 << bus);
  NChannels = 0;
  for (uint8_t bus=0; bus<2; bus++)
    NChannels += NChans[bus];
}


void InputTDM::clearChannels() {
  NChannels = 0;
  for (uint8_t bus=0; bus<2; bus++) {
    NChans[bus] = 0;
    DataPins[bus] = 0;
    NDataPins[bus] = 0;
  }
  TDMUse = 0;
  Channels[0] = '\0';
  NReverse = 1;
}


void InputTDM::setChannelMapping(TDM_BUS bus, uint8_t *chanmap,
				 uint8_t nchans) {
  uint8_t c = 0;
  for (; (c<nchans) && (c<MaxChanMap); c++)
    UserChanMap[bus][c] = chanmap[c];
  for (; c<MaxChanMap; c++)
    UserChanMap[bus][c] = 0xff;
}


void InputTDM::clearChannelMapping(TDM_BUS bus) {
  for (uint8_t c=0; c<MaxChanMap; c++)
    UserChanMap[bus][c] = 0xff;
}


void InputTDM::clearChannelMapping() {
  for (uint8_t bus=0; bus<2; bus++) {
    for (uint8_t c=0; c<MaxChanMap; c++)
      UserChanMap[bus][c] = 0xff;
  }
}


void InputTDM::setRoll(int8_t n) {
  NRoll = n;
}


void InputTDM::setReverse(uint8_t n) {
  NReverse = n > 1 ? n : 1;
}


bool InputTDM::swapLR() const {
  return NReverse == 2;
}


void InputTDM::setSwapLR(bool swap) {
  setReverse(2);
}


void InputTDM::configurePins(bool usemclk, uint8_t sre, uint8_t speed, uint8_t dse) {
  UseMCLK = usemclk;
  SRE = sre & 0x01;
  Speed = speed &= 0x03;
  DSE = dse & 0x07;
}


size_t InputTDM::counter(TDM_BUS bus) const {
  return DMACounter[bus];
}


bool InputTDM::check(uint8_t nchannels, Stream &stream) {
  if (!Input::check(nchannels, stream))
    return false;
  if ( Rate < 1 ) {
    stream.println("ERROR: no sampling rate specfied.");
    Rate = 0;
    NChannels = 0;
    return false;
  }
  if (NBuffer < TDM_FRAMES*8) {
    stream.printf("ERROR: no buffer allocated or buffer too small. NBuffer=%d\n", NBuffer);
    Rate = 0;
    NChannels = 0;
    return false;
  }
  if (bufferTime() < 0.1)
    stream.printf("WARNING: buffer time %.0fms should be larger than 100ms!\n",
		  1000.0*bufferTime());
  if (NChannels < 1) {
    stream.println("ERROR: no channels specified.");
    Rate = 0;
    NChannels = 0;
    return false;
  }
  for (uint8_t bus=0; bus<2; bus++) {
    if (UserChanMap[bus][0] != 0xff) {
      for (uint8_t c=0; (c<NChans[bus]) && (c<MaxChanMap); c++) {
	if (UserChanMap[bus][c] == 0xff) {
	  stream.printf("ERROR: user-defined channel mapping on TDM%d does not match number of channels %d at channel %d!\n", bus, NChans[bus], c);
	  Rate = 0;
	  NChannels = 0;
	  return false;
	}
      }
      if ((NChans[bus] < MaxChanMap) &&
	  (UserChanMap[bus][NChans[bus]] != 0xff)) {
	stream.printf("ERROR: user-defined channel mapping on TDM%d exceeds number of channels %d!\n", bus, NChans[bus]);
	Rate = 0;
	NChannels = 0;
	return false;
      }
    }
  }
#if defined(KINETISK)
  if (DataPins[TDM1] != 1 << DATA_A) {
    stream.printf("ERROR: only one data pin on TDM bus supported! Got %02x.\n",
		  DataPins[TDM1]);
    Rate = 0;
    NChannels = 0;
    return false;
  }
#elif defined(__IMXRT1062__)
  if (DataPins[TDM2] != 0 && DataPins[TDM2] != 1 << DATA_A) {
    stream.printf("ERROR: only one data pin on TDM2 bus supported! Got %02x.\n",
		  DataPins[TDM2]);
    Rate = 0;
    NChannels = 0;
    return false;
  }
#endif
  return true;
}

  
void InputTDM::report(Stream &stream) {
  char gs[16];
  gainStr(gs, 16);
  char hps[16];
  sprintf(hps, "%.1fHz", highpass());
  float bt = bufferTime();
  stream.println("TDM settings:");
  stream.printf("  rate:       %.1fkHz\n", 0.001*Rate);
  stream.printf("  resolution: %dbits\n", Bits);
  stream.printf("  nchannels:  %d\n", NChannels);
  stream.printf("  channels:   %s\n", Channels);
  stream.printf("  npins:      %d\n", NDataPins[0] + NDataPins[1]);
  stream.printf("  source:     %s\n", sourceStr());
  stream.printf("  pregain:    %g\n", pregain());
  stream.printf("  gain:       %s\n", gs);
  stream.printf("  highpass:   %s\n", hps);
  stream.printf("  nroll:      %d\n", NRoll);
  stream.printf("  nreverse:   %d\n", NReverse);
  stream.printf("  MCLKpin:    %d\n", UseMCLK);
  stream.printf("  SRE:        %d\n", SRE);
  stream.printf("  SPEED:      %d\n", Speed);
  stream.printf("  DSE:        %d\n", DSE);
  for (uint8_t bus=0; bus<2; bus++) {
    if (NChans[bus] > 0) {
      stream.printf("  mapping:    TDM%d", bus);
      for (uint8_t c=0; c < NChans[bus]; c++) {
	if (c > 0)
	  stream.print(",");
	stream.printf(" %d", ChanMap[bus][c]);
      }
      stream.println();
    }
  }
  if (bt < 1.0)
    stream.printf("  buffer:     %.0fms (%d samples)\n", 1000.0*bt, nbuffer());
  else
    stream.printf("  buffer:     %.2fs (%d samples)\n", bt, nbuffer());
  stream.printf("  DMA time:   %.1fms\n", 1000.0*DMABufferTime());
  stream.println();
}


void InputTDM::setWaveHeader(WaveHeader &wave) const {
  DataWorker::setWaveHeader(wave);
  if (strlen(Channels) > 0)
    wave.setChannels(Channels);
}


#if defined(KINETISK)
#if F_CPU == 180000000
  #define MCLK_SRC  0
#elif F_CPU == 216000000
  #define MCLK_SRC  1
#elif F_CPU == 240000000
  #define MCLK_SRC  0
#elif F_CPU == 256000000
  #define MCLK_SRC  1
#endif

#ifndef MCLK_SRC
#if F_CPU >= 20000000
  #define MCLK_SRC  3  // the PLL
#else
  #define MCLK_SRC  0  // system clock
#endif
#endif
#endif


void InputTDM::begin(Stream &stream) {
  if (Bits == 0 || Rate == 0) {
    stream.println("ERROR in starting TDM bus: bit resultion or sampling rate not yet specified.");
    return;
  }
  
  // the following is config_tdm() from output_tdm.cpp of the Audio library
  // merged with the setI2SFreq() function of Frank B from the Teensy forum
  // and with the config_tdm() from https://github.com/h4yn0nnym0u5e/Audio/blob/feature/multi-TDM/output_tdm.cpp for handling multiple data pins of the TDM bus.
  
#if defined(KINETISK)
  
  typedef struct {
    uint8_t mult;
    uint16_t div;
  } tmclk;

  const int numfreqs = 14;
  const uint32_t samplefreqs[numfreqs] = { 8000, 11025, 16000, 22050, 32000, 44100, (uint32_t)44117.64706 , 48000, 88200, (uint32_t)44117.64706 * 2, 96000, 176400, (uint32_t)44117.64706 * 4, 192000};

#if (F_PLL==16000000)
  const tmclk clkArr[numfreqs] = {{16, 125}, {148, 839}, {32, 125}, {145, 411}, {64, 125}, {151, 214}, {12, 17}, {96, 125}, {151, 107}, {24, 17}, {192, 125}, {127, 45}, {48, 17}, {255, 83} };
#elif (F_PLL==72000000)
  const tmclk clkArr[numfreqs] = {{32, 1125}, {49, 1250}, {64, 1125}, {49, 625}, {128, 1125}, {98, 625}, {8, 51}, {64, 375}, {196, 625}, {16, 51}, {128, 375}, {249, 397}, {32, 51}, {185, 271} };
#elif (F_PLL==96000000)
  const tmclk clkArr[numfreqs] = {{8, 375}, {73, 2483}, {16, 375}, {147, 2500}, {32, 375}, {147, 1250}, {2, 17}, {16, 125}, {147, 625}, {4, 17}, {32, 125}, {151, 321}, {8, 17}, {64, 125} };
#elif (F_PLL==120000000)
  const tmclk clkArr[numfreqs] = {{32, 1875}, {89, 3784}, {64, 1875}, {147, 3125}, {128, 1875}, {205, 2179}, {8, 85}, {64, 625}, {89, 473}, {16, 85}, {128, 625}, {178, 473}, {32, 85}, {145, 354} };
#elif (F_PLL==144000000)
  const tmclk clkArr[numfreqs] = {{16, 1125}, {49, 2500}, {32, 1125}, {49, 1250}, {64, 1125}, {49, 625}, {4, 51}, {32, 375}, {98, 625}, {8, 51}, {64, 375}, {196, 625}, {16, 51}, {128, 375} };
#elif (F_PLL==168000000)
  const tmclk clkArr[numfreqs] = {{32, 2625}, {21, 1250}, {64, 2625}, {21, 625}, {128, 2625}, {42, 625}, {8, 119}, {64, 875}, {84, 625}, {16, 119}, {128, 875}, {168, 625}, {32, 119}, {189, 646} };
#elif (F_PLL==180000000)
  const tmclk clkArr[numfreqs] = {{46, 4043}, {49, 3125}, {73, 3208}, {98, 3125}, {183, 4021}, {196, 3125}, {16, 255}, {128, 1875}, {107, 853}, {32, 255}, {219, 1604}, {214, 853}, {64, 255}, {219, 802} };
#elif (F_PLL==192000000)
  const tmclk clkArr[numfreqs] = {{4, 375}, {37, 2517}, {8, 375}, {73, 2483}, {16, 375}, {147, 2500}, {1, 17}, {8, 125}, {147, 1250}, {2, 17}, {16, 125}, {147, 625}, {4, 17}, {32, 125} };
#elif (F_PLL==216000000)
  const tmclk clkArr[numfreqs] = {{32, 3375}, {49, 3750}, {64, 3375}, {49, 1875}, {128, 3375}, {98, 1875}, {8, 153}, {64, 1125}, {196, 1875}, {16, 153}, {128, 1125}, {226, 1081}, {32, 153}, {147, 646} };
#elif (F_PLL==240000000)
  const tmclk clkArr[numfreqs] = {{16, 1875}, {29, 2466}, {32, 1875}, {89, 3784}, {64, 1875}, {147, 3125}, {4, 85}, {32, 625}, {205, 2179}, {8, 85}, {64, 625}, {89, 473}, {16, 85}, {128, 625} };
#endif
  
  SIM_SCGC6 |= SIM_SCGC6_I2S;
  SIM_SCGC7 |= SIM_SCGC7_DMA;
  SIM_SCGC6 |= SIM_SCGC6_DMAMUX;

  // if either transmitter or receiver is enabled, do nothing
  if (I2S0_TCSR & I2S_TCSR_TE) return;
  if (I2S0_RCSR & I2S_RCSR_RE) return;

  // enable MCLK output
  I2S0_MCR = I2S_MCR_MICS(MCLK_SRC) | I2S_MCR_MOE;

  bool rate_found = false;
  for (int f = 0; f < numfreqs; f++) {
    if (Rate*DownSample == samplefreqs[f]) {
      while (I2S0_MCR & I2S_MCR_DUF);
      I2S0_MDR = I2S_MDR_FRACT((clkArr[f].mult - 1)) | I2S_MDR_DIVIDE((clkArr[f].div - 1));
      Rate = round(((float)F_PLL / 256.0) * clkArr[f].mult / clkArr[f].div / DownSample); //return real freq
      rate_found = true;
    }
  }
  if (!rate_found) {
    stream.printf("ERROR in starting TDM bus: invalid sampling rate %d Hz.\n", Rate);
    Rate = 0;
    return;
  }

  // configure transmitter
  I2S0_TMR = 0;
  I2S0_TCR1 = I2S_TCR1_TFW(4);
  I2S0_TCR2 = I2S_TCR2_SYNC(0) | I2S_TCR2_BCP | I2S_TCR2_MSEL(1)
    | I2S_TCR2_BCD | I2S_TCR2_DIV(0);
  I2S0_TCR3 = I2S_TCR3_TCE;
  I2S0_TCR4 = I2S_TCR4_FRSZ(7) | I2S_TCR4_SYWD(0) | I2S_TCR4_MF
    | I2S_TCR4_FSE | I2S_TCR4_FSD;
  I2S0_TCR5 = I2S_TCR5_WNW(31) | I2S_TCR5_W0W(31) | I2S_TCR5_FBT(31);

  // configure receiver (sync'd to transmitter clocks)
  I2S0_RMR = 0;
  I2S0_RCR1 = I2S_RCR1_RFW(4);
  I2S0_RCR2 = I2S_RCR2_SYNC(1) | I2S_TCR2_BCP | I2S_RCR2_MSEL(1)
    | I2S_RCR2_BCD | I2S_RCR2_DIV(0);
  I2S0_RCR3 = I2S_RCR3_RCE;
  I2S0_RCR4 = I2S_RCR4_FRSZ(7) | I2S_RCR4_SYWD(0) | I2S_RCR4_MF
    | I2S_RCR4_FSE | I2S_RCR4_FSD;
  I2S0_RCR5 = I2S_RCR5_WNW(31) | I2S_RCR5_W0W(31) | I2S_RCR5_FBT(31);

  // configure pin mux for 3 clock signals
  CORE_PIN23_CONFIG = PORT_PCR_MUX(6); // pin 23, PTC2, I2S0_TX_FS (LRCLK) - 44.1kHz
  CORE_PIN9_CONFIG  = PORT_PCR_MUX(6); // pin  9, PTC3, I2S0_TX_BCLK  - 11.2 MHz
  CORE_PIN11_CONFIG = PORT_PCR_MUX(6); // pin 11, PTC6, I2S0_MCLK - 22.5 MHz

#elif defined(__IMXRT1062__)
  
  uint32_t txPinMask = 1;
  uint32_t rxPinMask = 1;

  if (TDMUse & (1 << TDM1)) {
    // retrieve existing pin mask values:
    txPinMask = (I2S1_TCR3 / I2S_TCR3_TCE) & 0x0F;
    rxPinMask = (I2S1_RCR3 / I2S_RCR3_RCE) & 0x0F;
    //Serial.printf("txPinMask %04x\n", txPinMask);
    //Serial.printf("rxPinMask %04x\n", rxPinMask);
    // create updated masks, if needed:
    rxPinMask |= DataPins[TDM1];
    //Serial.printf("rx new    %04x\n", rxPinMask);
    // maybe just:
    // rxPinMask = DataPins[TDM1];
    // because this is called only once.
    
    CCM_CCGR5 |= CCM_CCGR5_SAI1(CCM_CCGR_ON);
    // if either transmitter or receiver is enabled, do nothing
    if (I2S1_TCSR & I2S_TCSR_TE) return;
    if (I2S1_RCSR & I2S_RCSR_RE) return;
  }
  if (TDMUse & (1 << TDM2)) {
    CCM_CCGR5 |= CCM_CCGR5_SAI2(CCM_CCGR_ON);

    // if either transmitter or receiver is enabled, do nothing
    if (I2S2_TCSR & I2S_TCSR_TE) return;
    if (I2S2_RCSR & I2S_RCSR_RE) return;
  }
  
  // PLL:
  int fs = Rate*DownSample;
  // PLL between 27*24 = 648MHz und 54*24=1296MHz
  // Handle samplerates below 10K different
  int n1;
  if(fs > 10000) {
    n1 = 4; //SAI prescaler 4 => (n1*n2) = multiple of 4
  } else {
    n1 = 8;
  }
  int n2 = 1 + (24000000 * 27) / (fs * 256 * n1);
  if (n2 > 63) {
    // n2 must fit into a 6-bit field
    stream.printf("ERROR in starting TDM bus: n2 exceeds 63 - %d\n",n2);
    return;
  }

  double C = ((double)fs * 256 * n1 * n2) / 24000000;
  //  stream.printf("%6d : n1 = %d, n2 = %d, C = %12.6f ", freq, n1, n2, C);
  int c0 = C;
  int c2 = 10000;
  int c1 = C * c2 - (c0 * c2);
  //  stream.printf("c0 = %d, c1 = %d, c2 = %d\n", c0, c1, c2);
  set_audioClock(c0, c1, c2, true);

  n1 = n1 / 2; // double speed for TDM
  
  if (TDMUse & (1 << TDM1)) {
    // clear SAI1_CLK register locations
    CCM_CSCMR1 = (CCM_CSCMR1 & ~(CCM_CSCMR1_SAI1_CLK_SEL_MASK))
      | CCM_CSCMR1_SAI1_CLK_SEL(2); // &0x03 // (0,1,2): PLL3PFD0, PLL5, PLL4

    CCM_CS1CDR = (CCM_CS1CDR & ~(CCM_CS1CDR_SAI1_CLK_PRED_MASK | CCM_CS1CDR_SAI1_CLK_PODF_MASK))
      | CCM_CS1CDR_SAI1_CLK_PRED(n1 - 1)  // &0x07
      | CCM_CS1CDR_SAI1_CLK_PODF(n2 - 1); // &0x3f

    IOMUXC_GPR_GPR1 = (IOMUXC_GPR_GPR1 & ~(IOMUXC_GPR_GPR1_SAI1_MCLK1_SEL_MASK))
      | (IOMUXC_GPR_GPR1_SAI1_MCLK_DIR | IOMUXC_GPR_GPR1_SAI1_MCLK1_SEL(0));	// select MCLK

    // configure transmitter
    int tsync = 1;
    int rsync = 0;
    int frame_size = Bits == 32 ? TDM_FRAME_SIZE_32BIT : TDM_FRAME_SIZE_16BIT; // 8 32-bit or 16 16-bit words per frame

    I2S1_TMR = 0;
    I2S1_TCR1 = I2S_TCR1_RFW(4);
    I2S1_TCR2 = I2S_TCR2_SYNC(tsync) | I2S_TCR2_BCP | I2S_TCR2_MSEL(1)
      | I2S_TCR2_BCD | I2S_TCR2_DIV(0);
    I2S1_TCR3 = I2S_TCR3_TCE * txPinMask;
    I2S1_TCR4 = I2S_TCR4_FRSZ(frame_size - 1) | I2S_TCR4_SYWD(0) | I2S_TCR4_MF
      | I2S_TCR4_FSE | I2S_TCR4_FSD |
      (txPinMask > 0x01 ? I2S_TCR4_FCOMB_ENABLED_ON_WRITES : 0);
    I2S1_TCR5 = I2S_TCR5_WNW(31) | I2S_TCR5_W0W(31) | I2S_TCR5_FBT(31);

    // configure receiver (sync'd to transmitter clocks)
    I2S1_RMR = 0;
    I2S1_RCR1 = I2S_RCR1_RFW(4);
    I2S1_RCR2 = I2S_RCR2_SYNC(rsync) | I2S_TCR2_BCP | I2S_RCR2_MSEL(1)
      | I2S_RCR2_BCD | I2S_RCR2_DIV(0);
    I2S1_RCR3 = I2S_RCR3_RCE * rxPinMask;
    I2S1_RCR4 = I2S_RCR4_FRSZ(frame_size - 1) | I2S_RCR4_SYWD(0) | I2S_RCR4_MF
      | I2S_RCR4_FSE | I2S_RCR4_FSD |
      (rxPinMask > 0x01 ? I2S_RCR4_FCOMB_ENABLED_ON_READS : 0);
    I2S1_RCR5 = I2S_RCR5_WNW(31) | I2S_RCR5_W0W(31) | I2S_RCR5_FBT(31);

    // configure pins:
    CORE_PIN23_CONFIG = 3;  // MCLK              on pin 23
    CORE_PIN21_CONFIG = 3;  // RX_BCLK           on pin 21
    CORE_PIN20_CONFIG = 3;  // RX_SYNC (LRCLK)   on pin 20
    if (!UseMCLK) {
      pinMode(23, OUTPUT);    // disable MCLK on pin 23
      digitalWrite(23, LOW);
    }
    
    // configure output clock pulses:    
    uint32_t clearpadconfig = IOMUXC_PAD_SRE | IOMUXC_PAD_SPEED(3) | IOMUXC_PAD_DSE(7);
    uint32_t padconfig = IOMUXC_PAD_SRE*SRE | IOMUXC_PAD_SPEED(Speed) | IOMUXC_PAD_DSE(DSE);

    // defaults from Teensy library are 000010B0, i.e. SRE=0 DSE=6 SPEED=2
    CORE_PIN21_PADCONFIG = (CORE_PIN21_PADCONFIG & ~clearpadconfig) | padconfig;
    CORE_PIN20_PADCONFIG = (CORE_PIN20_PADCONFIG & ~clearpadconfig) | padconfig;
  }
  if (TDMUse & (1 << TDM2)) {
    // clear SAI2_CLK register locations
    CCM_CSCMR1 = (CCM_CSCMR1 & ~(CCM_CSCMR1_SAI2_CLK_SEL_MASK))
      | CCM_CSCMR1_SAI2_CLK_SEL(2); // &0x03 // (0,1,2): PLL3PFD0, PLL5, PLL4

    CCM_CS2CDR = (CCM_CS2CDR & ~(CCM_CS2CDR_SAI2_CLK_PRED_MASK | CCM_CS2CDR_SAI2_CLK_PODF_MASK))
      | CCM_CS2CDR_SAI2_CLK_PRED(n1-1)  // &0x07
      | CCM_CS2CDR_SAI2_CLK_PODF(n2-1); // &0x3f

    IOMUXC_GPR_GPR1 = (IOMUXC_GPR_GPR1 & ~(IOMUXC_GPR_GPR1_SAI2_MCLK3_SEL_MASK))
      | (IOMUXC_GPR_GPR1_SAI2_MCLK_DIR | IOMUXC_GPR_GPR1_SAI2_MCLK3_SEL(0));	// select MCLK

    // configure transmitter
    int tsync = 0;
    int rsync = 1;

    I2S2_TMR = 0;
    I2S2_TCR1 = I2S_TCR1_RFW(4);
    I2S2_TCR2 = I2S_TCR2_SYNC(tsync) | I2S_TCR2_BCP | I2S_TCR2_MSEL(1)
      | I2S_TCR2_BCD | I2S_TCR2_DIV(0);
    I2S2_TCR3 = I2S_TCR3_TCE;
    I2S2_TCR4 = I2S_TCR4_FRSZ(7) | I2S_TCR4_SYWD(0) | I2S_TCR4_MF
      | I2S_TCR4_FSE | I2S_TCR4_FSD;
    I2S2_TCR5 = I2S_TCR5_WNW(31) | I2S_TCR5_W0W(31) | I2S_TCR5_FBT(31);

    // configure receiver (sync'd to transmitter clocks)
    I2S2_RMR = 0;
    I2S2_RCR1 = I2S_RCR1_RFW(4);
    I2S2_RCR2 = I2S_RCR2_SYNC(rsync) | I2S_TCR2_BCP | I2S_RCR2_MSEL(1)
      | I2S_RCR2_BCD | I2S_RCR2_DIV(0);
    I2S2_RCR3 = I2S_RCR3_RCE;
    I2S2_RCR4 = I2S_RCR4_FRSZ(7) | I2S_RCR4_SYWD(0) | I2S_RCR4_MF
      | I2S_RCR4_FSE | I2S_RCR4_FSD;
    I2S2_RCR5 = I2S_RCR5_WNW(31) | I2S_RCR5_W0W(31) | I2S_RCR5_FBT(31);

    // configure pins:
    CORE_PIN33_CONFIG = 2;  // MCLK            on pin 33
    CORE_PIN4_CONFIG  = 2;  // TX_BCLK         on pin 4
    CORE_PIN3_CONFIG  = 2;  // TX_SYNC (LRCLK) on pin 3

    if (!UseMCLK) {
      pinMode(33, OUTPUT);    // disable MCLK on pin 33
      digitalWrite(23, LOW);
    }
    
    // configure output clock pulses:    
    uint32_t clearpadconfig = IOMUXC_PAD_SRE | IOMUXC_PAD_SPEED(3) | IOMUXC_PAD_DSE(7);
    uint32_t padconfig = IOMUXC_PAD_SRE*SRE | IOMUXC_PAD_SPEED(Speed) | IOMUXC_PAD_DSE(DSE);

    // defaults from Teensy library are 000010B0, i.e. SRE=0 DSE=6 SPEED=2
    CORE_PIN4_PADCONFIG = (CORE_PIN4_PADCONFIG & ~clearpadconfig) | padconfig;
    CORE_PIN3_PADCONFIG = (CORE_PIN3_PADCONFIG & ~clearpadconfig) | padconfig;
  }

#endif
}


void InputTDM::start() {
  reset();   // resets the buffer and consumers
             // (they also might want to know about Rate)

  // channel mapping and channel strings:
  Channels[0] = '\0';
  for (uint8_t bus=0; bus<2; bus++) {
    if (TDMUse & (1 << bus)) {
      // init mapping of channels:
      uint8_t chan_map[MaxChanMap];
      if (UserChanMap[bus][0] == 0xff) {
	for (uint8_t c=0; c < NChans[bus]; c++)
	  chan_map[c] = c;
      }
      else {
	// take user-supplied channel mapping:
	for (uint8_t c=0; c < NChans[bus]; c++) {
	  if (UserChanMap[bus][c] == 0xff) {
	    Serial.println("ERROR! Invalid user-defined channel mapping!");
	    return;
	  }
	  chan_map[c] = UserChanMap[bus][c];
	}
      }
      // roll channel order:
      if (NRoll != 0) {
	uint8_t chan_map_orig[MaxChanMap];
	for (uint8_t c=0; c < NChans[bus]; c++)
	  chan_map_orig[c] = chan_map[c];
	for (uint8_t c=0; c < NChans[bus]; c++)
	  chan_map[c] = chan_map_orig[(c + NRoll + NChans[bus])%NChans[bus]];
      }
      // reverse blocks of channels:
      if (NReverse > 1) {
	for (uint8_t c=0; c < NChans[bus]; c+=NReverse) {
	  for (uint8_t i=0; i < NReverse/2; i++) {
	    uint8_t sc = chan_map[c + i];
	    chan_map[c + i] = chan_map[c + NReverse - 1 - i];
	    chan_map[c + NReverse - 1 - i] = sc;
	  }
	}
      }
      // disentangle DMA buffer from multiple data pins:
      // data pin A:    0, 1, 2, 3, 4, 5, 6, 7, 8
      // data pins A+B: 0, 8, 1, 9,  2, 10, 3, 11,  4, 12, 5, 13,  6, 14, 7, 15
      uint8_t c=0;
      for (uint8_t p=0; p < NDataPins[bus]; p++) {
	for (uint8_t k=0; k < NChans[bus]; k+=NDataPins[bus])
	  ChanMap[bus][p + k] = chan_map[c++];
      }
      // prefix for channel strings indicating TDM bus:
      char prefix[8] = "";
      if (TDMUse == 3)
	sprintf(prefix, "%d", bus);
      // do we have several chips and need to indicate them?
      bool chips = false;
      for (uint8_t j=1; j < NChans[bus]; j++) {
	if (ChanChips[bus][j] != ChanChips[bus][0]) {
	  chips = true;
	  break;
	}
      }
      // generate channel string:
      bool chips_id = chips && (NDataPins[bus] == 1) && (TDMUse == 3);
      uint8_t chan_map_rev[MaxChanMap];
      for (uint8_t c=0; c < NChans[bus]; c++)
	chan_map_rev[chan_map[c]] = c;
      for (uint8_t k=0; k < NChans[bus]; k++) {
        if (strlen(Channels) + 16 >= MaxChannelStr)
	  break;
	uint8_t c = chan_map_rev[k];
	if (ChanStrs[bus][c] == 0)
	  continue;
	if (strlen(Channels) > 0)
	  strcat(Channels, ",");
	size_t ncs = strlen(Channels);
	strcat(Channels, prefix);
	if (NDataPins[bus] > 1 || chips_id)
	  sprintf(Channels + strlen(Channels), "%c", 'A' + ChanPins[bus][c]);
	if (chips)
	  sprintf(Channels + strlen(Channels), "%d", ChanChips[bus][c]);
	if (strlen(Channels) > ncs)
	  strcat(Channels, "-");
	strcat(Channels, ChanStrs[bus][c]);
      }
    }
  }
  
  // this is begin() from input_tdm.cpp of the Audio library
  for (uint8_t bus=0; bus<2; bus++) {
    if (TDMUse & (1 << bus)) {
      DataHead[bus] = 0;
      DMACounter[bus] = 0;
      DMA[bus].begin(true); // Allocate the DMA channel first
      DMA[bus].disable();

      // TODO: should we set & clear the I2S_RCSR_SR bit here?
#if defined(KINETISK)
      CORE_PIN13_CONFIG = PORT_PCR_MUX(4); // pin 13, PTC5, I2S0_RXD0
      NDataPins[bus] = 1;
      DMA[bus].TCD->SADDR = &I2S0_RDR0;
      DMA[bus].TCD->SOFF = 0;
      DMA[bus].TCD->ATTR = DMA_TCD_ATTR_SSIZE(2) | DMA_TCD_ATTR_DSIZE(2);
      DMA[bus].TCD->NBYTES_MLNO = 4;
      DMA[bus].TCD->SLAST = 0;
      DMA[bus].TCD->DADDR = TDMDMA.Buffer32Bit[bus];
      DMA[bus].TCD->DOFF = 4;
      DMA[bus].TCD->CITER_ELINKNO = sizeof(TDMDMA.Buffer32Bit[bus]) / 4;
      DMA[bus].TCD->DLASTSGA = -sizeof(TDMDMA.Buffer32Bit[bus]);
      DMA[bus].TCD->BITER_ELINKNO = sizeof(TDMDMA.Buffer32Bit[bus]) / 4;
      DMA[bus].TCD->CSR = DMA_TCD_CSR_INTHALF | DMA_TCD_CSR_INTMAJOR;
      DMA[bus].triggerAtHardwareEvent(DMAMUX_SOURCE_I2S0_RX);

      // enable receive RE and bit clock BCE:
      I2S0_RCSR |= I2S_RCSR_RE | I2S_RCSR_BCE | I2S_RCSR_FRDE | I2S_RCSR_FR;
      I2S0_TCSR |= I2S_TCSR_TE | I2S_TCSR_BCE; // TX clock enable, because sync'd to TX
      DMA[bus].attachInterrupt(Bits == 32 ? ISR32Bit0 :  ISR16Bit0);

#elif defined(__IMXRT1062__)

      // receive data pin:
      if (bus == TDM1) {
	// multi data pin setup from
	// https://github.com/h4yn0nnym0u5e/Audio/blob/feature/multi-TDM/input_tdm.cpp
	NDataPins[bus] = 0;
	if (DataPins[bus] & (1 << DATA_D)) {
	  CORE_PIN32_CONFIG = 3; // 1:RX_DATA3
	  IOMUXC_SAI1_RX_DATA3_SELECT_INPUT = 1;
	  NDataPins[bus]++;
	}
	if (DataPins[bus] & (1 << DATA_C)) {
	  CORE_PIN9_CONFIG = 3;  // 1:RX_DATA2
	  IOMUXC_SAI1_RX_DATA2_SELECT_INPUT = 1;
	  NDataPins[bus]++;
	}
	if (DataPins[bus] & (1 << DATA_B)) {
	  CORE_PIN6_CONFIG = 3;  // 1:RX_DATA1
	  IOMUXC_SAI1_RX_DATA1_SELECT_INPUT = 1;
	  NDataPins[bus]++;
	}
	if (DataPins[bus] & (1 << DATA_A)) {
	  CORE_PIN8_CONFIG = 3;  // 1:RX_DATA0
	  IOMUXC_SAI1_RX_DATA0_SELECT_INPUT = 2;
	  NDataPins[bus]++;
	}
	DMA[bus].TCD->SADDR = &I2S1_RDR0;
      }
      else if (bus == TDM2) {
	CORE_PIN5_CONFIG = 2;  // 2:RX_DATA0
	IOMUXC_SAI2_RX_DATA0_SELECT_INPUT = 0;
	NDataPins[bus] = 1;
	DMA[bus].TCD->SADDR = &I2S2_RDR0;
      }
      DMA[bus].TCD->SOFF = 0;
      DMA[bus].TCD->ATTR = DMA_TCD_ATTR_SSIZE(2) | DMA_TCD_ATTR_DSIZE(2);
      DMA[bus].TCD->NBYTES_MLNO = 4;
      DMA[bus].TCD->SLAST = 0;
      DMA[bus].TCD->DADDR = TDMDMA.Buffer32Bit[bus];
      DMA[bus].TCD->DOFF = 4;
      DMA[bus].TCD->CITER_ELINKNO = sizeof(TDMDMA.Buffer32Bit[bus]) / 4;
      DMA[bus].TCD->DLASTSGA = -sizeof(TDMDMA.Buffer32Bit[bus]);
      DMA[bus].TCD->BITER_ELINKNO = sizeof(TDMDMA.Buffer32Bit[bus]) / 4;
      DMA[bus].TCD->CSR = DMA_TCD_CSR_INTHALF | DMA_TCD_CSR_INTMAJOR;
      DMA[bus].triggerAtHardwareEvent(bus==TDM1?DMAMUX_SOURCE_SAI1_RX:DMAMUX_SOURCE_SAI2_RX);
      if (Bits == 32)
	DMA[bus].attachInterrupt(bus==TDM1?ISR32Bit0:ISR32Bit1);
      else
	DMA[bus].attachInterrupt(bus==TDM1?ISR16Bit0:ISR16Bit1);

      // TODO: zapDMA()? probably not, because we enable the DMAs only at the very end.
      //https://github.com/h4yn0nnym0u5e/Audio/blob/feature/multi-TDM/output_tdm.cpp

      // enable RX RE and bit clock BCE:
      if (bus == TDM1) {
	I2S1_RCSR = I2S_RCSR_RE | I2S_RCSR_BCE | I2S_RCSR_FRDE | I2S_RCSR_FR;
      }
      else if (bus == TDM2) {
	I2S2_RCSR |= I2S_RCSR_RE | I2S_RCSR_BCE | I2S_RCSR_FRDE | I2S_RCSR_FR;
	I2S2_TCSR |= I2S_TCSR_TE | I2S_TCSR_BCE;
      }
#endif
    }
  }
  
#if defined(__IMXRT1062__)
  if (TDMUse == 3)
    DataHead[TDM2] = NChans[TDM1];
#endif
  
  for (uint8_t bus=0; bus<2; bus++) {
    if (TDMUse & (1 << bus))
      DMA[bus].enable();
  }

  if (TDMUse > 0)
    Input::start();
}


void InputTDM::stop() {
  for (uint8_t bus=0; bus<2; bus++) {
    if (TDMUse & (1 << bus)) {
      DMA[bus].disable();
      DMA[bus].detachInterrupt();
    }
  }
  // disable RX, bit clock, and core clock gate CCG:
#if defined(KINETISK)
  if (TDMUse & (1 << TDM1)) {
    I2S0_RCSR &= ~(I2S_RCSR_RE | I2S_RCSR_BCE | I2S_RCSR_FRDE | I2S_RCSR_FR);
    I2S0_TCSR &= ~(I2S_TCSR_TE | I2S_TCSR_BCE);
  }
#elif defined(__IMXRT1062__)
  if (TDMUse & (1 << TDM1)) {
    I2S1_RCSR = 0;
  }
  else if (TDMUse & (1 << TDM2)) {
    I2S2_RCSR = ~(I2S_RCSR_RE | I2S_RCSR_BCE | I2S_RCSR_FRDE | I2S_RCSR_FR);
    I2S2_TCSR = ~(I2S_TCSR_TE | I2S_TCSR_BCE);
  }
  /*
  // this is not good:
  CCM_ANALOG_PLL_AUDIO |= CCM_ANALOG_PLL_AUDIO_POWERDOWN; // switch off PLL
  CCM_ANALOG_PLL_AUDIO &= ~CCM_ANALOG_PLL_AUDIO_ENABLE;   // disable PLL
  //begin() will not recover the PLL!
  if (TDMUse & (1 << TDM1)) {
    CCM_CCGR5 &= ~CCM_CCGR5_SAI1(CCM_CCGR_ON);
  }
  else if (TDMUse & (1 << TDM2)) {
    CCM_CCGR5 &= ~CCM_CCGR5_SAI2(CCM_CCGR_ON);
  }
  */
#endif
  Input::stop();
}


void InputTDM::TDMISR16Bit(uint8_t bus) {
  uint32_t daddr = (uint32_t)(DMA[bus].TCD->DADDR);
  DMA[bus].clearInterrupt();

  const uint16_t *src;
  if (daddr < (uint32_t)TDMDMA.Buffer16Bit[bus] + sizeof(TDMDMA.Buffer16Bit[bus]) / 2) {
    // DMA is receiving to the first half of the buffer
    // need to remove data from the second half
    src = &(TDMDMA.Buffer16Bit[bus][TDM_FRAMES*TDM_FRAME_SIZE_16BIT/2]);
  } else {
    // DMA is receiving to the second half of the buffer
    // need to remove data from the first half
    src = &(TDMDMA.Buffer16Bit[bus][0]);
  }

  if (DataHead[bus] >= NBuffer)
    DataHead[bus] -= NBuffer;

#if IMXRT_CACHE_ENABLED >= 1
  arm_dcache_delete((void*)src, sizeof(TDMDMA.Buffer16Bit[bus]) / 2);
#endif
  // copy from src into cyclic buffer:
  uint8_t nchannels = NChans[bus];
  uint8_t npins = NDataPins[bus];
  sample_t buffer[nchannels];
  for (size_t i=0; i < TDM_FRAMES/2/DownSample/npins; i++) {
    const sample_t *slot = (const sample_t *)src;
    const uint8_t *chanmap = ChanMap[bus];
    for (uint8_t c=0; c < nchannels; c++)
      buffer[*chanmap++] = *slot++; // TODO: what happens if part of frame is used only?
    memcpy((void *)&Buffer[DataHead[bus]], (void *)buffer, sizeof(buffer));
    DataHead[bus] += NChannels;
    if (DataHead[bus] >= NBuffer)
      DataHead[bus] -= NBuffer;
    // next frames:
    for (unsigned int j=0; j < DownSample; j++)
      src += TDM_FRAME_SIZE_16BIT*npins;
  }
  DMACounter[bus]++;
#if defined(__IMXRT1062__)
  if (TDMUse == 3) {
    if (DMACounter[TDM1] == DMACounter[TDM2]) {
      if (DataHead[TDM1] < Index)
	Cycle++;
      Index = DataHead[TDM1];
    }
  } else
#endif
  {
    if (DataHead[bus] < Index)
      Cycle++;
    Index = DataHead[bus];
  }
}


void InputTDM::TDMISR32Bit(uint8_t bus) {
  uint32_t daddr = (uint32_t)(DMA[bus].TCD->DADDR);
  DMA[bus].clearInterrupt();

  const uint32_t *src;
  if (daddr < (uint32_t)TDMDMA.Buffer32Bit[bus] + sizeof(TDMDMA.Buffer32Bit[bus]) / 2) {
    // DMA is receiving to the first half of the buffer
    // need to remove data from the second half
    src = &(TDMDMA.Buffer32Bit[bus][TDM_FRAMES*TDM_FRAME_SIZE_32BIT/2]);
  } else {
    // DMA is receiving to the second half of the buffer
    // need to remove data from the first half
    src = &(TDMDMA.Buffer32Bit[bus][0]);
  }

  if (DataHead[bus] >= NBuffer)
    DataHead[bus] -= NBuffer;

#if IMXRT_CACHE_ENABLED >= 1
  arm_dcache_delete((void*)src, sizeof(TDMDMA.Buffer32Bit[bus]) / 2);
#endif
  // copy from src into cyclic buffer:
  uint8_t nchannels = NChans[bus];
  uint8_t npins = NDataPins[bus];
  sample_t buffer[nchannels];
  for (size_t i=0; i < TDM_FRAMES/2/DownSample/npins; i++) {
    const sample_t *slot = (const sample_t *)src;
    const uint8_t *chanmap = ChanMap[bus];
    for (uint8_t c=0; c < nchannels; c++) { // TODO: what happens if part of frame is used only?
      slot++;  // skip least significant word
      buffer[*chanmap++] = *slot++;
    }
    memcpy((void *)&Buffer[DataHead[bus]], (void *)buffer, sizeof(buffer));
    DataHead[bus] += NChannels;
    if (DataHead[bus] >= NBuffer)
      DataHead[bus] -= NBuffer;
    // next frames:
    for (unsigned int j=0; j < DownSample; j++)
      src += TDM_FRAME_SIZE_32BIT*npins;
  }
  DMACounter[bus]++;
#if defined(__IMXRT1062__)
  if (TDMUse == 3) {
    if (DMACounter[TDM1] == DMACounter[TDM2]) {
      if (DataHead[TDM1] < Index)
	Cycle++;
      Index = DataHead[TDM1];
    }
  } else
#endif
  {
    if (DataHead[bus] < Index)
      Cycle++;
    Index = DataHead[bus];
  }
}


void InputTDM::ISR16Bit0() {
  TDM->TDMISR16Bit(TDM1);
}


void InputTDM::ISR32Bit0() {
  TDM->TDMISR32Bit(TDM1);
}


#if defined(__IMXRT1062__)

void InputTDM::ISR16Bit1() {
  TDM->TDMISR16Bit(TDM2);
}


void InputTDM::ISR32Bit1() {
  TDM->TDMISR32Bit(TDM2);
}

#endif

#endif


