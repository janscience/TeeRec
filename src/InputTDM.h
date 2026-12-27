
/*
  InputTDM - Streaming TDM data from both TDM bus and multiple TDM data pins into a single cyclic buffer.
  Created by Jan Benda, July 4th, 2023.
  Heavily based on input_tdm.h of the Teensy Audio library.

  The Teensy is the master producing the MCLK, BCLK, and LRCLK.

  Based on input_tdm.h and input_tdm.cpp of the [Teensy Audio
  library](https://github.com/PaulStoffregen/Audio) and the
  setI2SFreq() function introduced by Frank B on the [Teensy
  forum](https://forum.pjrc.com/threads/38753-Discussion-about-a-simple-way-to-change-the-sample-rate/page4),
  see also [Frank's bat
  detector](https://forum.pjrc.com/threads/38988-Bat-detector) and the
  [Teensy
  Batdetector](https://github.com/CorBer/teensy_batdetector/releases/tag/v1.6).
  Multiple TDM data pin support is based on
  https://github.com/h4yn0nnym0u5e/Audio/blob/feature/multi-TDM/input_tdm.cpp .
*/

#ifndef InputTDM_h
#define InputTDM_h


#include <Arduino.h>
#include <DMAChannel.h>
#include <Input.h>

// from https://github.com/h4yn0nnym0u5e/Audio/blob/feature/multi-TDM/output_tdm.h :

// not defined in imxrt.h:

#define I2S_TCR3_CFR (1UL<<24) 
#define I2S_RCR3_CFR (1UL<<24) 
#define I2S_RCR4_FCOMB(n)               ((uint32_t)(n & 0x3)<<26)	// FIFO Combine Mode
#define I2S_RCR4_FCOMB_DISABLED          I2S_RCR4_FCOMB(0) // No FIFO combining
#define I2S_RCR4_FCOMB_ENABLED_ON_WRITES I2S_RCR4_FCOMB(1) 
#define I2S_RCR4_FCOMB_ENABLED_ON_READS  I2S_RCR4_FCOMB(2) // <-- this is the one we want
#define I2S_RCR4_FCOMB_ENABLED_ON_RW     I2S_RCR4_FCOMB(3)
#define I2S_TCR4_FCOMB(n)               ((uint32_t)(n & 0x3)<<26)	// FIFO Combine Mode
#define I2S_TCR4_FCOMB_DISABLED          I2S_TCR4_FCOMB(0)
#define I2S_TCR4_FCOMB_ENABLED_ON_READS  I2S_TCR4_FCOMB(1) 
#define I2S_TCR4_FCOMB_ENABLED_ON_WRITES I2S_TCR4_FCOMB(2) // <--- this is the one we want
#define I2S_TCR4_FCOMB_ENABLED_ON_RW     I2S_TCR4_FCOMB(3)


class InputTDM : public Input {

 public:
  
  enum TDM_BUS {
    TDM1=0,     // Teensy 3: pin 13, Teensy 4: pin 8
#if defined(__IMXRT1062__)
    TDM2=1      // Teensy 4: pin 5
#endif
  };
  
  enum TDM_DATA {
    DATA_A = 0,
#if defined(__IMXRT1062__)
    DATA_B = 1,   // Teensy 4: pin 6
    DATA_C = 2,   // Teensy 4: pin 9
    DATA_D = 3    // Teensy 4: pin 32
#endif
  };
  
  InputTDM(volatile sample_t *buffer, size_t nbuffer);

  static InputTDM *TDM;
  
  // Set resolution of data slots to bits per sample.
  virtual void setResolution(uint8_t bits);

  // When transfering data from the TDM data stream to the buffer,
  // downsample them by n samples.
  void downSample(uint8_t n);

  // Return total number of channels multiplexed into the buffer.
  uint8_t nchannels() const { return NChannels; };
  
  // Set number of channels of the first TDM bus using the first
  // data pin to nchannels.
  virtual void setNChannels(uint8_t nchannels);

  // Return number of channels recorded from the given TDM bus.
  uint8_t nchannels(TDM_BUS bus) const { return NChans[bus]; };
  
  // Set number of channels of the TDM bus using
  // data pin to nchannels.
  void setNChannels(TDM_BUS bus, TDM_DATA pin, uint8_t nchannels);
  
  // Increment number of channels of the TDM bus using data pin by nchannels.
  void addNChannels(TDM_BUS bus, TDM_DATA pin, uint8_t nchannels,
		    const char *chan_strs[]);
  
  // Return in chans of size nchans the string with the channels
  // in the order they are multiplexed into the buffer.
  // This channel string neds to be set before via setChannelsStr().
  virtual void channelsStr(char *chans, size_t nchans) const;
  
  // Set string identifying channel pins.
  // Len of cs must be smaller than MaxChannels bytes.
  void setChannelsStr(const char *cs);
  
  // Clear the channels for a given TDM bus.
  void clearChannels(TDM_BUS bus);
  
  // Clear the channel configuration of all TDM buses.
  virtual void clearChannels();

  // Map slots from DMA buffer to channels in the buffer.
  void setChannelMapping(TDM_BUS bus, uint8_t *chanmap, uint8_t nchans);

  // Clear user defined channel mapping of specified TDM bus.
  void clearChannelMapping(TDM_BUS bus);

  // Clear all user defined channel mappings.
  void clearChannelMapping();

  // Number of positions the channel mapping is shifted.
  uint8_t roll() const { return NRoll; };

  // Roll the channel mapping by N.
  // E.g. if n=2 and we have 8 channels, then the channel order is
  // 2, 3, 4, 5, 6, 7, 0, 1
  void setRoll(int8_t n);

  // Size of blocks of channels being reversed in their order.
  uint8_t reverse() const { return NReverse; };

  // Set blocks of channels to be reversed.
  // E.g. if n=4, then the channel order is
  // 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, ...
  void setReverse(uint8_t n);

  // Swap left/right channels.
  // True if number of reversed channels is two.
  bool swapLR() const;

  // Set whether to swap left/right channels.
  // Calls setReverse(2).
  void setSwapLR(bool swap=true);

  // MCLK is available on master clock pins 23 and 33.
  bool useMCLKPin() const { return UseMCLK; }

  // Slew rate enabled on clock pins.
  bool sre() const { return (SRE == 1); }

  // Output buffer bandwidth class 0-3 of clock pins, default=2. The lower the less aggressive edges..
  uint8_t speed() const { return Speed; }

  // Drive strength of clock pins. 0=driver off, 1=150Ω, 2=75Ω, 3=50Ω ... 7=20Ω (strongest), default=6.
  uint8_t dse() const { return Speed; }

  // Configure TDM bus pins of the Teensy.
  // usemclk: make MCLK available on master clock pins 23 and 33.
  // sre (slew rate enable): 0=slow slew rate (default), 1=fast slew rate
  // speed: output buffer bandwidth class 0-3, default=2. The lower the less aggressive edges.
  // dse (drive strength): 0=driver off, 1=150Ω, 2=75Ω, 3=50Ω ... 7=20Ω (strongest), default=6.
  // If there is crosstalk make it weaker.
  void configurePins(bool usemclk=true, uint8_t sre=0, uint8_t speed=2, uint8_t dse=6);

  // Return DMA counter for specified TDM bus.
  size_t counter(TDM_BUS bus) const;
  
  // Check validity of buffers and channels.
  // Returns true if everything is ok.
  // Otherwise print warnings on Serial.
  // If nchannels is greater than zero, check will fail if
  // the number of configured channels does not match nchannels.
  // If successfull, you may remove this check from your code.
  virtual bool check(uint8_t nchannels=0, Stream &stream=Serial);

  // Print current settings on Serial.
  virtual void report(Stream &stream=Serial);
 
  // Add metadata to the header of a wave file holding the data of the
  // buffer.
  virtual void setWaveHeader(WaveHeader &wave) const;

  // Start generation of clock signals.
  // Need to setup resolution and sampling rate before.
  virtual void begin(Stream &stream=Serial);

  // Start data transfer to buffer.
  virtual void start();

  // Stop data transfer to buffer.
  virtual void stop();

  // Maximum size of channel descriptor string.
  static const size_t MaxChannelStr = 512;

  
protected:
  
  static DMAChannel DMA[2];
  volatile size_t DMACounter[2];  // total count of TDMBuffer segments
  volatile size_t DataHead[2];    // current index for each TDM bus for writing. Only used in isr.

  // Transfer data from DMA buffer.
  void TDMISR16Bit(uint8_t tdm);
  void TDMISR32Bit(uint8_t tdm);
  static void ISR16Bit0();
  static void ISR32Bit0();
#if defined(__IMXRT1062__)
  static void ISR16Bit1();
  static void ISR32Bit1();
#endif
  
  uint8_t DownSample;
  uint8_t NReverse;
  int8_t NRoll;

  bool UseMCLK;
  uint8_t SRE;
  uint8_t Speed;
  uint8_t DSE;

  char Channels[MaxChannelStr];

  uint8_t TDMUse;
  uint8_t NChans[2];
  uint8_t DataPins[2];
  uint8_t NDataPins[2];
  
  static const size_t MaxChanMap = 64;
  const char *ChanStrs[2][MaxChanMap];
  TDM_DATA ChanPins[2][MaxChanMap];
  uint8_t ChanChips[2][MaxChanMap];
  uint8_t ChanMap[2][MaxChanMap];
  uint8_t UserChanMap[2][MaxChanMap];
  
};


#endif
