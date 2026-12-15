/*
  ControlTLV320ADC - Control a TI TLV320ADC chip.
  Created by Jan Benda, March 20th, 2026.
*/

#ifndef ControlTLV320ADC_h
#define ControlTLV320ADC_h


#include <Arduino.h>
#include <Wire.h>
#include <Device.h>
#include <InputTDM.h>


#define TLV320_I2C_ADDR1     0x4C
#define TLV320_I2C_ADDR2     0x4D
#define TLV320_I2C_ADDR3     0x4E
#define TLV320_I2C_ADDR4     0x4F


class ControlTLV320ADC : public Device {
  
public:

  static const size_t MaxSamplingRates = 7;
  static const uint32_t SamplingRates[MaxSamplingRates];
  static const uint8_t BitBits[4];
  
  enum DATA_BITS : uint8_t {
    BIT16,
    BIT20,
    BIT24,
    BIT32
  };

  enum IMPEDANCE : uint8_t {
    IMP_025,   // 2.5kOhm
    IMP_100,   // 10kOhm
    IMP_200    // 20kOhm
  };

  enum COUPLING : uint8_t {
    AC_CPL,
    DC_CPL
  };

  enum HIGHPASS : uint8_t {
    CUSTOM_HP,
    LOW_HP,
    MED_HP,
    HIGH_HP
  };

  enum LOWPASS : uint8_t {
    LINEAR,
    LOW_LATENCY,
    ULTRALOW_LATENCY
  };

  enum BIAS : uint8_t {
    BIAS_VREF,
    BIAS_VREF11,
    BIAS_AVDD
  };

  enum FULLSCALE : uint8_t {
    FULLSCALE_275 = 0,
    FULLSCALE_250 = 1,
    FULLSCALE_137 = 2
  };

  /* Do not initialize TLV320 yet. */
  ControlTLV320ADC();

  /* Communicate with TLV chip using defaut I2C bus
     and address (one of TLV320_I2C_ADDR*).
     TDM data go on pin on bus. */
  ControlTLV320ADC(uint8_t address, InputTDM::TDM_BUS bus=InputTDM::TDM1,
		   InputTDM::TDM_DATA pin=InputTDM::DATA_A);

  /* Communicate with TLV chip using wire, address (one of TLV320_I2C_ADDR*),
     TDM bus and pin. */
  ControlTLV320ADC(TwoWire &wire, uint8_t address=TLV320_I2C_ADDR1,
		   InputTDM::TDM_BUS bus=InputTDM::TDM1,
		   InputTDM::TDM_DATA pin=InputTDM::DATA_A);

  /* Initialize TLV320 with already provided address and I2C bus.
     You need to initialize I2C by calling `Wire.begin()` before. */
  bool begin();
  
  /* Initialize TLV320 with address (one of TLV320_I2C_ADDR*)
     on default I2C bus.
     You need to initialize I2C by calling `Wire.begin()` before. */
  bool begin(uint8_t address);

  /* Initialize TLV320 with address (one of TLV320_I2C_ADDR*) on I2C bus.
     You need to initialize I2C by calling `wire.begin()` before. */
  bool begin(TwoWire &wire, uint8_t address=TLV320_I2C_ADDR1);
  
  /* Set sampling rate per channel in Hertz. */
  bool setRate(InputTDM &tdm, uint32_t rate);

  /* Set resolution of samples transmitted over TDM bus.
     Call before seting up channels. */
  void setResolution(DATA_BITS bits);

  /* Return the input channel as a string. */
  const char *channelStr(uint8_t channel);
  
  /* Setup input channel as output channel. */
  bool setupChannel(uint8_t channel, Input::SOURCE source=Input::DIFFERENTIAL,
		    IMPEDANCE impedance=IMP_025, COUPLING coupling=AC_CPL,
		    int8_t slot=-1, uint8_t offs=0);
  
  /* Setup input channels as output channels. */
  bool setupChannels(uint8_t n_chans, Input::SOURCE source=Input::DIFFERENTIAL,
		     IMPEDANCE impedance=IMP_025, COUPLING coupling=AC_CPL,
		     int8_t slot=-1, uint8_t offs=0);

  /* Set (microphone) bias voltage and fullscale reference VREF.
     Call this before setupI2S() or setupTDM(). */
  bool setBias(BIAS bias=BIAS_VREF, FULLSCALE fullscale=FULLSCALE_275);
  
  /* Setup ASI output.
     Call this after specifying sampling rate, resolution, and channels.
     Set tdm true for TDM bus, false for I2S bus.
     Get recorded data from I2S bus with AudioInputI2S.
     Set ASI configuration for registers ASI_CFG0 and ASI_CFG1.
     ASI_CFG0 sets only the first 4 bits.
     
     ASI_CFG0 bit 0: TX_FILL (0 transmit 0, 1 use Hi-Z for unuesd cycles)
     ASI_CFG0 bit 1: TX_EDGE (0 default, 1 inverted)
     ASI_CFG0 bit 2: BCLK_POL (0 default, 1 inverted)
     ASI_CFG0 bit 3: FSYNC_POL (0 default, 1 inverted)
     ASI_CFG1 bit 7: TX_LSB (0 LSB for full cycle, 1 LSB for first half, Hi-Z for second)
     ASI_CFG1 bit 5-6: TX_KEEPER (0 disabled, 1 enabled, 2 LSB one cycle, 3 LSB one and half cycles)
     ASI_CFG1 bit 0-4: TX_OFFSET (0 - 31)

     Notes:
     - Set TX_FILL for shared bus.
     - Set TX_EDGE at high sampling rates (see page 4 in sbaa383c.pdf)?
     - Only for the one chip directly connected to host enable bus keeper and set TX_LSB
  */
  bool setup(bool tdm=true, uint8_t ASI_CFG0=0x00, uint8_t ASI_CFG1=0x00);
  
  /* Setup TDM output and notify tdm.
     Call this after specifying sampling rate, resolution, and channels.
     See setup() for details. */
  bool setupTDM(InputTDM &tdm, uint8_t ASI_CFG0=0x00, uint8_t ASI_CFG1=0x00);

  /* The TDM bus on which this TLV320 chip transmits data. */
  InputTDM::TDM_BUS TDMBus() const { return Bus; };

  /* The TDM data pin on which this TLV320 chip transmits data. */
  InputTDM::TDM_DATA TDMPin() const { return Pin; };

  /* Convert a gain factor to gain level in decibel. */
  float gainToDecibel(float gain);

  /* Convert a gain level in decibel to a gain factor. */
  float gainFromDecibel(float level);
  
  /* Return the gain set for channel in dB. */
  float gainDecibel(uint8_t channel);

  /* Set gain of channel to level dB,
     between 0 and 42dB in steps of 1dB.
     Returns the set gain level in dB or NAN on failure. */
  float setGainDecibel(uint8_t channel, float level);
  
  /* Return the gain set for output channel adc as a factor. */
  float gain(uint8_t channel);

  /* Set gain of a channel as a factor, between 1 and 100.
     Returns the set gain or NAN on failure. */
  float setGain(uint8_t channel, float gain);
  
  /* Return the gain set for all channels in dB. */
  float gainDecibel();

  /* Set gain of all channels to level in dB,
     between 0 and 42dB in steps of 1dB.
     Pass the actually set gain on to tdm and return it. */
  float setGainDecibel(InputTDM &tdm, float level);
  
  /* Return the gain set for all channels as a factor. */
  float gain();

  /* Set gain of all channels to gain as a factor,
     between 1 and 100.
     Pass the actually set gain on to tdm and return it. */
  float setGain(InputTDM &tdm, float gain);
  
  /* Return the digital volume set for all channels in dB. */
  float volumeDecibel();

  /* Set volume of all channels to gain in dB,
     between -100 and 27dB in steps of 0.5dB.
     Return the actually set gain and pass it on to tdm. */
  float setVolumeDecibel(InputTDM &tdm, float level);

  /* If smooth then smoothly ramp to new gains. */
  bool setSmoothGainChange(bool smooth=true);
  
  /*! Setup digital low- and highpass filter.
      Highpass cutoff frequencies:
      LOW_HP: 0.00025*rate
      MED_HP: 0.002*rate
      HIGH_HP: 0.008*rate
      CUSTOM_HP: take cutoff frequency from cutoff.
      Needs to be called *after* the sampling rate has been set. */
  bool setFilters(LOWPASS lowpass=LINEAR, HIGHPASS highpass=LOW_HP,
		  float cutoff=0.0);

  /*! Enter power down mode. */
  bool powerdown();

  /*! Switch back into active mode. */
  bool powerup();

  /* Print channel configuration Serial. */
  void printChannel(uint8_t channel);

  /* Print state (all status registers) to Serial. */
  void printState();

  /* Print values of all DSP coefficients to Serial */
  void printDSPCoefficients();

  
protected:

  void setGainUnit(InputTDM &tdm);
    
  unsigned int readTLV(uint16_t address);
  bool writeTLV(uint16_t address, uint8_t val);
  uint8_t goToPage(uint8_t page);

  bool setActive();

  uint32_t readCoefficient(uint16_t address);
  bool writeCoefficient(uint16_t address, float coef);
  
  TwoWire *I2CBus;
  uint8_t I2CAddress;
  uint8_t CurrentPage;
  uint32_t Rate;
  DATA_BITS Bits;
  Input::SOURCE Source;
  uint8_t UseChannel[4];  // 0: unused, 1: single ended, 2: differential
  int NChannels;
  InputTDM::TDM_BUS Bus;
  InputTDM::TDM_DATA Pin;
  bool UseBias;
  static const int WriteDelay = 1;

  static const char *ImpedanceStrings[4];
  static const char *LowpassStrings[3];
  static const char *OnOffStrings[2];
  float MaxAmplmV;
  float PGAGain;
  float VolumeGain;
  float Highpass;
  char PGAGainStr[8];
  char VolumeStr[8];
  char HighpassStr[8];
  char ASICfg0Str[72];
  char ASICfg1Str[48];
  
};


#endif

