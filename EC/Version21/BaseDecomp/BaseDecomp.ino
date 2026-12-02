#include "SdFat_Adafruit_Fork.h"
#include <Adafruit_SPIFlash.h>
#include <Arduino.h>
#include <ArduinoECCX08.h>
#include <SAMD_SafeFlashStorage.h>
#include <SPI.h>
#include <cstdint>
#include <stdarg.h>
#include <drl-max7456.h>

#include "DANMsger.h"
#include "wiring_private.h"

#define VERSION 21

#define OSD_LOS_PIN 10
#define OSD_CS 19
#define FLASH_CS 42
#define BUZZER_PIN 53
#define LED_PIN 48
#define USER_BUTTON 11
#define ADC_CS_PIN 9

#define IMU_ACCEL_CS_PIN 52
#define IMU_GYRO_CS_PIN 51

#define F_LOG "/log.csv"
#define F_CRASH_LOG "/crashlog.json"
#define F_FCMCAL "FCMCalibration.txt"

#define DOUBLE_TAP_MAGIC 0xf01669efUL
#define BOOT_DOUBLE_TAP_ADDRESS (HSRAM_ADDR + HSRAM_SIZE - 4)

// DAN MSGERS
//  MAX MSG SIZE: 2080
//  CTM USES SERCOM4, adr: 0x20011dac
//  LEDC USES SERCOM0, adr: 0x20011e00
//  IRC USES SERCOM0, adr: 0x20011e24
//  MMC USES SERCOM1, adr: 0x20011ddc

// | Software object |  SERCOM |         Base |   Baud |
// | --------------- | ------: | -----------: | -----: |
// | `0x20012FF8`    | SERCOM4 | `0x43000000` | 115200 |
// | `0x20012E74`    | SERCOM0 | `0x40003000` | 115200 |
// | `0x20012B6C`    | SERCOM1 | `0x40003400` | 115200 |
// | `0x20012CF0`    | SERCOM3 | `0x41014000` | 115200 |

// Flash Address = 0x00063090 + (RAM Address − 0x20000000)

// Flash Structs (V21)
// FlASH ADR  | REASON                | PAGE SIZE | ADR IN RAM
// 0x00038000 | System Channel        | 1         | 0x20011EF4
// 0x00046000 | IR DISABLED           | 1         | 0x20011EAC
// 0x00042000 | UNKNOWN1              | 1         | 0x20011F84
// 0x00048000 | SD DISABLED           | 1         | 0x20011E4C
// 0x00026000 | ODS Disabled          | 1         | 0x20012014
// 0x00028000 | Telem Disabled        | 1         | 0x20011EC4
// 0x0003E000 | AIRR_MODE             | 1         | 0X20011F0C
// 0x00032000 | PDB Varaint           | 1         | 0x20011F24
// 0x0003A000 | Poll RC For Color     | 1         | 0x20012044
// 0x00058000 | OSD UPDATE RATE       | 4         | 0x20011F6C
// 0x0005A000 | OSDFontApplied        | 1         | 0x20012074
// 0x00040000 | OSD DEBUG MODE        | 1         | 0x20011F54
// 0x00056000 | OSD Display Volts     | 1         | 0x20011FE4
// 0x0002C000 | OSD LiPo Offset       | 4         | 0x20011F3C
// 0x0004A000 | OSD Diag Warn Overide | 1         | 0x20011E94
// 0x00044000 | Telemetry Update Rate | 4         | 0x2001208C
// 0x00024000 | TelemetryBlackBoxMode | 1         | 0x20011FB4
// 0x0002A000 | TelemWhileDisarmed    | 1         | 0x20011EDC
// 0x00054000 | TelemUseFcValues      | 1         | 0x200120BC
// 0x0004E000 | CameraType            | 1         | 0x2001205C
// 0x00052000 | UNKNOWN6              | 1         | 0x20011E7C
// 0x00034000 | UNKNOWN7              | 1         | 0x20011F9C
// 0x00050000 | UNKNOWN8              | 1         | 0x20011E64

// NOT LISTED:
//  20011FFC, IRCUpdateRate
//  2001202C, POLL FC ARM
//  200120A4, EC BLACKBOX
//  20011FCC, StorageDefaultsSet

struct DiagnosticsEntry {
  uint8_t status;
  char Errormsg[64];
};

DiagnosticsEntry OSDDiag[3] = {{0, "OK"}, {1, "OSD COM FAIL"}, {1, "OSD LOS"}}; //DONE

DiagnosticsEntry CTLDiag[4] = {
    {0, "OK"}, {1, "CTL COM FAIL"}, {0, "CTL OVERCUR"}, {0, "CTL UNDERCUR"}};

DiagnosticsEntry VTXDiag[3] = {
    {0, "OK"}, {0, "VTX OVERCUR"}, {0, "VTX UNDERCUR"}}; //DONE

DiagnosticsEntry FCDiag[7] = {
    {0, "OK"},         {1, "FC COM FAIL"},       {0, "FC BAD FW"},
    {0, "FC NO SBUS"}, {0, "FC ANGLE MISMATCH"}, {0, "FC NO GYRO"},
    {0, "FC WARNING"}};

DiagnosticsEntry LEDCDiag[3] = {
    {0, "OK"}, {1, "LEDC COM FAIL"}, {1, "LEDC BAD FW"}};

DiagnosticsEntry IMUDiag[2] = {{0, "OK"}, {1, "IMU COM FAIL"}};

DiagnosticsEntry CamDiag[2] = {{0, "OK"}, {1, "CAM NO CON"}};

DiagnosticsEntry IRCDiag[6] = {{0, "OK"},
                               {1, "IRC COM FAIL"},
                               {0, "IRC BAD FW"},
                               {0, "IRC ARM1 UNDERCUR"},
                               {0, "IRC ARM2 UNDERCUR"},
                               {0, "IRC SPINE UNDERCUR"}};

DiagnosticsEntry BaroDiag[2] = {{0, "OK"}, {1, "BARO COM FAIL"}};

DiagnosticsEntry MMCDiag[3] = {{0, "OK"}, {0, "MMC COM FAIL"}, {1, "MMC BAD FW"}};

DiagnosticsEntry FCM_ADCDiag[2] = {{0, "OK"}, {1, "FCM ADC COM FAIL"}};

DiagnosticsEntry VBATDiag[2] = {{0, "OK"}, {1, "VBAT FAULT"}};

DiagnosticsEntry V12Diag[2] = {{0, "OK"}, {1, "12V FAULT"}};

DiagnosticsEntry PDB_ADC[2] = {{0, "OK"}, {1, "PDB ADC COM FAIL"}};

DiagnosticsEntry QSPIDiag[3] = {{0, "OK"}, {1, "QSPI COM FAIL"}, {1, "QSPI MNT FAIL"}}; //DONE

DiagnosticsEntry EPROMDiag[2] = {{0, "OK"}, {1, "EEPROM COM FAIL"}};

DiagnosticsEntry RuncamDiag[2] = {{0, "OK"}, {1, "RUNCAM COM FAIL"}}; 

DiagnosticsEntry SECDiag[2] = {{0, "OK"}, {1, "SEC COM FAIL"}}; 

DiagnosticsEntry AngleDiag[3] = {{0, "OK"}, {0, "SM ANGLE"}, {0, "LG ANGLE"}};

enum DRONE_MODE { UNKNOWN, DISARMED, ARMED, KILLED, REVIVED, FAILSAFED };

enum OSD_DISPLAY_MODES { OSD_NONE, OSD_DEBUG, OSD_RACE };

// FLASH OBJECTS: (Shouldn't use this in newer versions)
FlashStorage(IRCUpdateRate, int);
FlashStorage(PollFcArm, int);
FlashStorage(EcBlackbox,
             int); // This uses the same adrs in the code, why? :shrug:
FlashStorage(SystemOverrideChannel,
             int); // This uses the same adrs in the code, why? :shrug:
FlashStorage(StorageDefaultsSet, int);

FlashStorage(systemChannel, int);
FlashStorage(IRdisable, int);
FlashStorage(unknown1, int); // DiagDisable?
FlashStorage(SDdisable, int);
FlashStorage(OSDdisable, int);
FlashStorage(Telemdisable, int);
FlashStorage(airrMode, int);
FlashStorage(PDBvaraint, int);
FlashStorage(PollRCforColor, int);
FlashStorage(OSDupdateRate, int);
FlashStorage(OSDFontApplied, int);
FlashStorage(OSDDebugMode, int);
FlashStorage(OSDDisplayVolts, int);
FlashStorage(OSDLiPoOffset, float);
FlashStorage(OSDDiagWarnOveride, int);
FlashStorage(TelemUpdateRate, int);
FlashStorage(TelemBlackboxMode, int);
FlashStorage(TelemWhileDisarmed, int);
FlashStorage(TelemUseFcValues, int);
FlashStorage(unknown5, int);
FlashStorage(unknown6, int);
FlashStorage(unknown7, int);
FlashStorage(unknown8, int);

//------------------------------------------------------------------------

Uart SerialCom1(&sercom1, 12, 13, SERCOM_RX_PAD_1, UART_TX_PAD_0);
Uart SerialCom4(&sercom4, 4, 7, SERCOM_RX_PAD_1, UART_TX_PAD_0);

Uart SerialCom0(&sercom0, 15, 17, SERCOM_RX_PAD_1, UART_TX_PAD_0);

void SERCOM0_0_Handler() { SerialCom0.IrqHandler(); }
void SERCOM0_1_Handler() { SerialCom0.IrqHandler(); }
void SERCOM0_2_Handler() { SerialCom0.IrqHandler(); }
void SERCOM0_3_Handler() { SerialCom0.IrqHandler(); }

void SERCOM1_0_Handler() { SerialCom1.IrqHandler(); }
void SERCOM1_1_Handler() { SerialCom1.IrqHandler(); }
void SERCOM1_2_Handler() { SerialCom1.IrqHandler(); }
void SERCOM1_3_Handler() { SerialCom1.IrqHandler(); }

void SERCOM4_0_Handler() { SerialCom4.IrqHandler(); }
void SERCOM4_1_Handler() { SerialCom4.IrqHandler(); }
void SERCOM4_2_Handler() { SerialCom4.IrqHandler(); }
void SERCOM4_3_Handler() { SerialCom4.IrqHandler(); }

DANMsger LEDCDANMsger(SerialCom0);

DANMsger CTMDANMsger(SerialCom4);

DANMsger MMCDANMsger(SerialCom1);

DANMsger IRCDANMsger(SerialCom0);

Adafruit_FlashTransport_QSPI flashTransport(PIN_QSPI_SCK, PIN_QSPI_CS,
                                            PIN_QSPI_IO0, PIN_QSPI_IO1,
                                            PIN_QSPI_IO2, PIN_QSPI_IO3);

Adafruit_SPIFlash flash(&flashTransport);

FatVolume fatfs;
File32 CurrentFile;

// Globals:
// OSD ----------------------------------
Max7456 osd;
int g_OSDDebugMode;
int g_OSDUpdateRate;
int g_OSDDisabled;
float g_OSDLiPoOffset;
int g_OSDDiagWarnOveride;
int g_OSDDisplayVolts;
int g_OSDFontApplied;
int g_LastOSDUpdateTime = 0;
int g_OSDNeedToDisplayWarnings = 0;
char g_CurrentDiagFault[32];
int g_lastOSDDebugMode = 0;
float g_OSDVoltage;

// IRC
int g_IRCDisabled;
int g_IRCUpdateRate;
int g_LastIRCUpdateTime = 0;
int g_LastIRCUpdateTimeCheck = 0;

// Telem
int g_TelemDisabled;
int g_TelemUpdateRate;
int g_TelemBlackboxMode;
int g_TelemWhileDisarmed;
int g_TelemUseFcValues;
int g_lastTelemUpdate;
int g_telemCycleIndex;
float g_telemetryYawAttitude;
float g_telemetryPitchAttitude;
float g_telemetryRollAttitude;
uint16_t g_telemetryRcChannelData[8];
uint16_t g_telemetryMotorStates[4];

// IMU
float g_imuPitch;
float g_imuRoll;
float g_imuYaw;

// ADC
float g_adcAltitude;
int g_adcVtxCurrentSense;
int g_adcCtmCurrentSense;
int g_adcVbatSense;
int g_adcSpineCurrentSense;
int g_adcArmLeftTopCurrent;
int g_adcArmLeftBottomCurrent;
int g_adcArmRightTopCurrent;
int g_adcArmRightBottomCurrent;

// Diagnostics
int g_DiagnosticsStartUpTime;
int g_diagnosticsChecked = 0;
int g_LastDiagnosticsUpdateTime = 0;
int g_DiagnosticsPreChecktime = 1 * 1000;
int g_DiagnosticsInitCheckTime = 7 * 1000; // Later Version use 8 seconds

// System
int g_DeltaTime = 0;
int g_SDDisabled;
int g_AirrMode;
int g_PDBVaraint;
int g_DroneMode = 1;
int g_VTXChannelNumber = 0;
int g_ECBlackBoxMode;
int g_SystemOverrideChannel;
int g_LastHeartBeatTime = 0;
int g_CommandState = 0;
uint8_t g_ResetReason;
int g_LastDroneStateUpdateTime = 0;
int g_HeartBeatCount = 0;
bool g_userButtonDown = 0;
int g_userButtonDownAt = 0;
int g_CurrentMuxSet = -1;
uint16_t g_CurrentControlState;
int g_currentLiPoVolts;

String g_RaceStatus;

int g_RSSI = -127;
int g_DroneHealth;
int g_FCRateSetting;

int g_flightModeFlags;
int g_DroneArmed;

int g_HPDriveTime;
int g_IRCVersion;
int g_LEDCVersion;
int g_MCCVersion;

// FC polls
int g_PollFCARM;
int g_PollRcForColor;

// DAN
uint8_t g_currentDANAddress = 0x40;

// Log Stuff
bool g_logFileOpened;
int g_FlashLogLastTick;

void PrintWithMillisLog(String input) {
  Serial.print(millis());
  Serial.print(F(": "));
  Serial.println(input);
}

void PrintWithMillisLog(const char* format, ...) {
  char textBuffer[80];
  int len = snprintf(textBuffer, sizeof(textBuffer), "%lu: ", millis());

  if (len > 0 && len < (int)sizeof(textBuffer)) {
    va_list args;
    va_start(args, format);
    vsnprintf(textBuffer + len, sizeof(textBuffer) - len, format, args);
    va_end(args);
  }

  Serial.println(textBuffer);
}

int SETUART3MUX(int target) {
  if (g_CurrentMuxSet == target)
    return 0;
  uint32_t pin2State = 0;
  switch (target) {
  case 0: // LEDC
    g_CurrentMuxSet = 0;
    digitalWrite(3, LOW);
    pin2State = 0;
    break;
  case 1: // CAM
    g_CurrentMuxSet = 1;
    digitalWrite(3, HIGH);
    pin2State = 0;
    break;
  case 2: // IRC
    g_CurrentMuxSet = 2;
    digitalWrite(3, LOW);
    pin2State = 1;
    break;
  case 3: // TES
    g_CurrentMuxSet = 3;
    digitalWrite(3, HIGH);
    pin2State = 1;
    break;
  default:
    return -1;
  }

  digitalWrite(2, pin2State);
  delay(20);
  return 0;
}

// STUB: NEEDS TO CREATE DAN MSGS AND FIX SERCOMS
void FUN_00009a38() {
  SPI.begin();

  Serial.begin(115200);
  Serial1.begin(115200); // SERCOM3

  SerialCom0.begin(115200);
  SerialCom4.begin(115200);
  SerialCom1.begin(115200);

  pinPeripheral(11, PIO_SERCOM);
  pinPeripheral(10, PIO_SERCOM);
  pinPeripheral(13, PIO_SERCOM);
  pinPeripheral(12, PIO_SERCOM);

  pinPeripheral(15, PIO_SERCOM);
  pinPeripheral(17, PIO_SERCOM);

  pinPeripheral(4, PIO_SERCOM);
  pinPeripheral(7, PIO_SERCOM);

  pinMode(3, OUTPUT);
  pinMode(2, OUTPUT);
  pinMode(16, OUTPUT);
  digitalWrite(16, LOW);
  // FUN_00005760();
  // CreateDANMsgers(CTM,0,0,uVar1,WriteSERCOM4,1);
  // CreateDANMsgers(LEDC,0,0,uVar1,WriteSERCOM0,1);
  // CreateDANMsgers(IRC,0,0,uVar1,WriteSERCOM0,1);
  // CreateDANMsgers(MMC,0,0,uVar1,WriteSERCOM1,1);
  // FUN_0000995c(DAT_00009b28);

  delay(2000);
}

// STUB: NEEDS UNKNOW WRITES
void SetStorageDefaults() {
  int varsSet = 0;
  StorageDefaultsSet.read(&varsSet);
  if (varsSet != 1) {
    Serial.println(F("Storage: Setting Defaults "));

    int IRCUpdate = 20000;
    IRCUpdateRate.write(IRCUpdate);

    int ECBlackBoxVal = 0;
    EcBlackbox.write(ECBlackBoxVal);

    int sysOverCH = 0;
    SystemOverrideChannel.write(sysOverCH);

    int airrModeVal = 0;
    airrMode.write(airrModeVal);

    int sysChan = 0;
    systemChannel.write(sysChan);

    int pollFCArmval = 0;
    PollFcArm.write(pollFCArmval);

    int PDBvar = 0;
    PDBvaraint.write(PDBvar);

    int PollRCC = 0;
    PollRCforColor.write(PollRCC);

    int valueToWrite = 250;
    OSDupdateRate.write(valueToWrite);

    int fontappl = 1;
    OSDFontApplied.write(fontappl);

    int OSDDEM = 2;
    OSDDebugMode.write(OSDDEM);

    int osddisvolts = 0;
    OSDDisplayVolts.write(osddisvolts);

    int osdLioff = 0;
    OSDLiPoOffset.write(osdLioff);

    int diagWarnOver = 0;
    OSDDiagWarnOveride.write(diagWarnOver);

    int val_20000 = 20000;
    TelemUpdateRate.write(val_20000);

    int TelemBBM = 0;
    TelemBlackboxMode.write(TelemBBM);

    int telemWD = 1;
    TelemWhileDisarmed.write(telemWD);

    int TelemUFCV = 1;
    TelemUseFcValues.write(TelemUFCV);

    int StorageDefaultsSetVal = 1;
    StorageDefaultsSet.write(StorageDefaultsSetVal);
  }
}

// DONE
void OSDInit() {
  if (g_OSDDisabled != 0)
    return;

  Serial.print(F("OSD Update Rate: "));
  OSDupdateRate.read(&g_OSDUpdateRate);
  Serial.println(g_OSDUpdateRate);

  Serial.print(F("OSD Debug Mode: "));
  OSDDebugMode.read(&g_OSDDebugMode);
  Serial.println(g_OSDDebugMode);

  Serial.print(F("OSD LiPo Voltage Offset: "));
  OSDLiPoOffset.read(&g_OSDLiPoOffset);
  Serial.println(g_OSDLiPoOffset);

  Serial.print(F("OSD Display Diagnostics Warnings Override: "));
  OSDDiagWarnOveride.read(&g_OSDDiagWarnOveride);
  Serial.println(g_OSDDiagWarnOveride);

  Serial.print(F("OSD Display Volts: "));
  OSDDisplayVolts.read(&g_OSDDisplayVolts);
  Serial.println(g_OSDDisplayVolts);

  pinMode(47, OUTPUT);
  pinMode(10, INPUT);
  digitalWrite(47, HIGH);
  delay(20);
  digitalWrite(47, LOW);
  delay(20);

  Serial.println(F("Initializing OSD..."));
  OSDDiag[1].status = osd.init(OSD_CS);

  osd.DetectAndSetVideoType();

  osd.setDisplayOffsets(60, 18);
  osd.setBlinkParams(3, 0);

  OSDFontApplied.read(&g_OSDFontApplied);
  if (g_OSDFontApplied != 1) {
    osd.UploadFont();
    osd.activateOSD();
    int val_1 = 1;
    OSDFontApplied.write(val_1);
    for (int i = 0; i < 255; i++) {
      int y = i / 20;
      int x = i % 20;

      byte uVar4 = i & 0xFF;

      byte targetX = (x + 3) & 0xFF;
      byte targetY = (y + 2) & 0xFF;

      osd.printMax7456Char(i, targetX, targetY, 0, 0);
    }
    delay(250);
    osd.clearScreen();
  } else {
    osd.activateOSD();
  }

  Serial.println(F("OSD: Initialized"));
  osd.print("OPEN DRL PROJECT", 0, 6, 0, 0);
  delay(1000);
  osd.clearScreen();
}

// Done
void GetResetReason(void) {
  uint8_t rcause = RSTC->RCAUSE.reg;

  if (rcause & (1 << 0)) {
    g_ResetReason = 0;
  } else if (rcause & (1 << 1)) {
    g_ResetReason = 1;
  } else if (rcause & (1 << 2)) {
    g_ResetReason = 2;
  } else if (rcause & (1 << 3)) {
    g_ResetReason = 3;
  } else if (rcause & (1 << 4)) {
    g_ResetReason = 4;
  } else if (rcause & (1 << 5)) {
    g_ResetReason = 5;
  } else if (rcause & (1 << 6)) {
    g_ResetReason = 6;
  } else if (rcause & (1 << 7)) {
    g_ResetReason = 7;
  } else {
    g_ResetReason = 8;
  }
}

// DONE
void GetSerialNumber() {

  pinMode(49, OUTPUT);
  pinMode(5, OUTPUT);
  digitalWrite(49, LOW);
  digitalWrite(5, LOW);
  pinMode(48, OUTPUT);
  digitalWrite(48, HIGH);
  pinMode(11, INPUT_PULLUP);
  pinMode(53, OUTPUT);
  pinMode(18, OUTPUT);
  digitalWrite(18, LOW);
  analogReadResolution(12);

  GetResetReason();

  PollFcArm.read(&g_PollFCARM);
  SDdisable.read(&g_SDDisabled);
  Telemdisable.read(&g_TelemDisabled);
  OSDdisable.read(&g_OSDDisabled);
  IRdisable.read(&g_IRCDisabled);
  PollRCforColor.read(&g_PollRcForColor);
  airrMode.read(&g_AirrMode);
  PDBvaraint.read(&g_PDBVaraint);

  volatile uint32_t *sn_word0 = (volatile uint32_t *)0x008061FC;
  volatile uint32_t *sn_word1 = (volatile uint32_t *)0x00806010;
  volatile uint32_t *sn_word2 = (volatile uint32_t *)0x00806014;
  volatile uint32_t *sn_word3 = (volatile uint32_t *)0x00806018;

  uint32_t w0 = *sn_word0;
  uint32_t w1 = *sn_word1;
  uint32_t w2 = *sn_word2;
  uint32_t w3 = *sn_word3;

  Serial.print(F("System: Serial number: "));

  char buffer[35];
  sprintf(buffer, "%08X%08X%08X%08X", w0, w1, w2, w3);

  Serial.println(buffer);
}

void SetupLogHeaders() {
  CurrentFile.println(
      F("Time,adcVtxCurrentSense,adcCtmCurrentSense,adcVbatSense,"
        "adcSpineCurrentSense,adcArmLeftTopCurrent,adcArmLeftBottomCurrent,"
        "adcArmRightTopCurrent,adcArmRightBottomCurrent,telemetryMotorStates[0]"
        ",telemetryMotorStates[1],telemetryMotorStates[2],telemetryMotorStates["
        "3],telemetryYawAttitude,telemetryPitchAttitude,telemetryRollAttitude,"
        "imuPitch,imuRoll,imuYaw,adcAltitude,telemetryRcChannelData[0],"
        "telemetryRcChannelData[1],telemetryRcChannelData[2],"
        "telemetryRcChannelData[3],telemetryRcChannelData[4],telemetryRcChan"));
}


void FlashInit() {

  if (!flash.begin()) {
    Serial.println(F("ERROR, failed to initialize flash chip!"));
    return;
  } else {
    Serial.print(F("Flash chip JEDEC ID: 0x"));
    Serial.println(flash.getJEDECID(), HEX);
  }

  if (!fatfs.begin(&flash)) {
    Serial.println(F("Error, failed to mount newly formatted filesystem!"));
    QSPIDiag[2].status = 1;
  } else {
    QSPIDiag[2].status = 0;
  }

  Serial.println(F("Deleting old Logs"));

  if (!fatfs.remove(F_LOG)) {
    Serial.println(F("Filesystem: ERROR, couldn't delete log.csv file!"));
  }

  CurrentFile = fatfs.open(F_LOG, FILE_WRITE);
  if (!CurrentFile) {
    Serial.println(F("Error, failed to open " F_LOG " for writing!"));
  } else {
    QSPIDiag[1].status = 0;
    Serial.println(F("Opened file " F_LOG " for writing/appending..."));
    g_logFileOpened = true;
  }
}

// DONE
void TelemetryInit() {
  if (g_TelemDisabled != 0)
    return;

  TelemUpdateRate.read(&g_TelemUpdateRate);

  Serial.print(F("Telemetry: Initialized with update rate "));
  Serial.println(g_TelemUpdateRate);

  TelemBlackboxMode.read(&g_TelemBlackboxMode);
  TelemWhileDisarmed.read(&g_TelemWhileDisarmed);
  TelemUseFcValues.read(&g_TelemUseFcValues);
}

// DONE
void IRInit() {
  IRCUpdateRate.read(&g_IRCUpdateRate);
  Serial.println(F("IR: Initialized."));
}

// DONE
void PrintDroneMode() {
  Serial.print(F("System State: "));
  if (g_DroneMode == DISARMED) {
    Serial.println(F("DISARMED"));
  } else if (g_DroneMode == ARMED) {
    Serial.println(F("ARMED"));
  } else if (g_DroneMode == KILLED) {
    Serial.println(F("KILLED"));
  } else if (g_DroneMode == REVIVED) {
    Serial.println(F("REVIVED"));
  } else if (g_DroneMode == FAILSAFED) {
    Serial.println(F("FAILSAFED"));
  } else {
    Serial.println(F("UNDEFINED"));
  }
}

// DONE
void ECInfo() {
  Serial.println(F("EC INFO>"));
  Serial.print(F("Firmware Version: "));
  Serial.println(VERSION);
  Serial.println(F("WARNING: EC INFO MODE: ENABLED"));
  Serial.println(F("WARNING: EC ERROR MODE: ENABLED"));
  Serial.println(F("WARNING: EC WARN MODE: ENABLED"));
  PrintDroneMode();
  Serial.print(F("Current Channel: "));
  Serial.println(g_VTXChannelNumber);
  Serial.print(F("SD Disabled: "));
  Serial.println(g_SDDisabled);
  Serial.print(F("Telemetry Disabled: "));
  Serial.println(g_TelemDisabled);
  Serial.print(F("OSD Disabled: "));
  Serial.println(g_OSDDisabled);
  Serial.print(F("IR Disabled: "));
  Serial.println(g_IRCDisabled);

  Serial.println(F(""));

  OSDupdateRate.read(&g_OSDUpdateRate);
  OSDDebugMode.read(&g_OSDDebugMode);
  Serial.print(F("OSD Update Rate: "));
  Serial.println(g_OSDUpdateRate);
  Serial.print(F("OSD Debug Mode: "));
  Serial.println(g_OSDDebugMode);

  Serial.println(F(""));

  Serial.print(F("Telemetry Update Rate: "));
  Serial.println(g_TelemUpdateRate);
  Serial.print(F("Telemetry Blackbox Mode: "));
  Serial.println(g_TelemBlackboxMode);

  Serial.println(F(""));

  Serial.print(F("Poll FC Arm: "));
  Serial.println(g_PollFCARM);

  Serial.println(F(""));

  EcBlackbox.read(&g_ECBlackBoxMode);
  SystemOverrideChannel.read(&g_SystemOverrideChannel);

  Serial.print(F("EC Blackbox: "));
  Serial.println(g_ECBlackBoxMode);
  Serial.print(F("System Override Channel: "));
  Serial.println(g_SystemOverrideChannel);
  Serial.print(F("IR Controller Channel Update Rate: "));
  Serial.println(g_IRCUpdateRate);
  Serial.print(F("AIRR Mode: "));
  Serial.println(g_AirrMode);

  Serial.println(F(""));

  Serial.println(F("<EC INFO"));
}

// DONE
void DiagnosticsInit() {
  g_DiagnosticsStartUpTime = millis();
  Serial.println(F("Diagnostics: Initialized"));
}

// STUB: NEEDS CONFIG
void ECCX08Init() {
  if (!ECCX08.begin()) {
    Serial.println(F("The ECC508/ECC608 is not connected"));
    return;
  }
  if (!ECCX08.locked()) {
    /*
    Serial.println(F("The ECC508/ECC608 is not locked, locking it now!"));
    if (!ECCX08.writeConfiguration()) {
      Serial.println(F("Writing ECCX08 configuration failed!"));
      return;
    }
    if (!ECCX08.lock()) {
      Serial.println(F("Locking ECCX08 configuration failed!"));
      return;
    }
    */

    Serial.println(F("ECCX08 locked successfully"));
    // FUN_00015cdc(DAT_00009434);
    // GenerateSelfSignedCert();
  }
}

// STUB
void setup() {
  FUN_00009a38(); // STUB
  Serial.println(F("<EC STARTUP>"));
  SetStorageDefaults(); // STUB
  FlashInit();          // STUB: FAIL/NOT DOING
  // ADCInit();
  GetSerialNumber(); // Done
  OSDInit();         // Done
  TelemetryInit();   // Done
  IRInit();          // Done
  ECCX08Init();      // STUB
  // IMU_INIT();
  // CameraInit();
  DiagnosticsInit(); // Done
  ECInfo();          // Done
}

int SetChannels(uint Channel) {
  // undefined1 *puVar1;
  char cVar2;

  // puVar1 = DAT_0000a7ac;
  if (Channel < 9) {
    if (Channel + 1 != (uint)g_VTXChannelNumber) {
      g_VTXChannelNumber = (byte)(Channel + 1);
      //*puVar1 = 1;
      //*DAT_0000a7b0 = 0;
      g_currentDANAddress = Channel ^ 0x40;
      cVar2 = '\0';
      goto LAB_0000a7a4;
    }
  }
  cVar2 = -1;
LAB_0000a7a4:
  return (int)cVar2;
}

void DisableIRC() {
  Serial.println(F("< IR DISABLE"));
  g_IRCDisabled = 1;
  return;
}

void DisableTelem() { g_TelemDisabled = 1; }

void FailsafeDrone() {
  // FUN_00007944();
  DisableTelem();
  DisableIRC();
  osd.clearScreen();
  osd.print("FAILSAFE     ", 1, 3, 0, 0);
}

void ReviveSystem() {

  // FUN_000079d4();
  digitalWrite(49, LOW);
  osd.clearScreen();
  osd.print("REVIVED     ", 1, 3, 0, 0);
}

void KillSystem() {

  // FUN_0000798c();
  digitalWrite(49, HIGH);
  DisableTelem();
  DisableIRC();

  osd.clearScreen();
  osd.print("KILLED      ", 1, 3, 0, 0);
}

// yes this allows a buffer overflow
// yes "we ball"
void GetSerialInputBuffer(char *Out) {
  int incomingByte;
  int index = 0;

  while ((incomingByte = Serial.read()) != -1) {
    Out[index] = (char)(incomingByte & 0xFF);
    index++;
  }
  Out[index] = '\0';
}

void SetTelemUpdateRate(int rate) {
  g_TelemUpdateRate = rate;
  TelemUpdateRate.write(rate);
}

void SetTelemetryBlackBoxMode(int mode) {
  g_TelemBlackboxMode = mode;
  TelemBlackboxMode.write(mode);
}

void SetTelemWhileDisarmed(int set) {
  g_TelemWhileDisarmed = set;
  TelemWhileDisarmed.write(set);
}

void SetTelemUseFCValues(int set) {
  g_TelemUseFcValues = set;
  TelemUseFcValues.write(set);
}

void SetAirrMode(int mode) {
  g_AirrMode = mode;
  airrMode.write(mode);
}

void SetOSDUpdateRate(int rate) {
  g_OSDUpdateRate = rate;
  OSDupdateRate.write(rate);
}

void SetOSDDebugMode(int mode) {
  g_OSDDebugMode = mode;
  OSDDebugMode.write(mode);
}

void SetOSDLipoOffset(float offset) {
  g_OSDLiPoOffset = offset;
  OSDLiPoOffset.write(offset);
}

void SetIRCUpdateRate(int rate) {
  g_IRCUpdateRate = rate;
  IRCUpdateRate.write(rate);
}

void PollRCForColor(int set) {
  g_PollRcForColor = set;
  PollRCforColor.write(set);
}

void SetPDBVaraint(int var) {
  g_PDBVaraint = var;
  PDBvaraint.write(var);
}

void SetDiagWarnOveride(int overide) {
  g_OSDDiagWarnOveride = overide;
  OSDDiagWarnOveride.write(overide);
}

int sendDANmsgToLEDC(DANPacket *msg, int msgLength) {
  char Success;
  int CurrentTime;
  int MsgSuccess;

  MsgSuccess = SETUART3MUX(0);
  if (MsgSuccess < 0) {
    Success = -1;
  } else {
    CurrentTime = millis();
    SerialCom0.write(0xba);
    SerialCom0.write(0xba);
    SerialCom0.write(0xba);
    MsgSuccess = LEDCDANMsger.PrepDanMsgForSending(
        msgLength, msg->MsgSrc, msg->MsgDest, msg->CmdID, msg->Payload);
    if (MsgSuccess == 0) {
    }
    Success = 0;
  }
  return (int)Success;
}

void LEDColorAdvance(void) {
  DANPacket msg;

  memset(&msg, 0, 2087);
  msg.CmdID = (uint8_t)DANCommandIDs::LED_COLOR_ADVANCE;
  msg.MsgSrc = g_currentDANAddress;
  msg.MsgDest = msg.MsgSrc & 15 ^ 0x50;
  sendDANmsgToLEDC(&msg, 0);
  return;
}

void SetDroneMode(int Mode) {
  if (!(Mode <= 5)) {
    return;
  }
  if (Mode == DISARMED) {
    if (g_DroneMode != ARMED && g_DroneMode != FAILSAFED) {
      return;
    }
    PrintWithMillisLog(F("< SYSTEM DISARMED >"));
    // FUN_00006968(1);
    g_DroneMode = Mode;
  } else if (Mode == ARMED) {
    if (g_DroneMode != DISARMED) {
      return;
    }
    PrintWithMillisLog(F("< SYSTEM ARMED >"));
    // FUN_00006968(0);
    g_DroneMode = Mode;
  } else if (Mode == KILLED) {
    PrintWithMillisLog(F("< SYSTEM KILLED >"));
    // DAT_0000a8bc = 1;
    if (g_DroneMode != KILLED) {
      // FUN_00006968(2);
    }
    KillSystem();
    g_DroneMode = Mode;
  } else if (Mode == REVIVED) {
    // if (*DAT_0000a8bc == 0) {
    //   return 0;
    // }
    // DAT_0000a8bc = 0;
    PrintWithMillisLog(F("< SYSTEM REVIVED >"));
    ReviveSystem();
    // FUN_00006968(4);
    g_DroneMode = Mode;
  } else if (Mode == FAILSAFED) {
    if (DISARMED < g_DroneMode - 1) {
      return;
    }
    PrintWithMillisLog(F("< SYSTEM FAILSAFED >"));
    // FUN_00006968(3);
    FailsafeDrone();
    g_DroneMode = Mode;
  }
}

void SetHPDriveTime(int time) {
  if (time == 0) {
    digitalWrite(18, LOW);
    g_HPDriveTime = -1;
  } else {
    digitalWrite(18, 1);
    if (time != 255) {
      g_HPDriveTime = millis() + time;
    }
  }
}

void jumpToBootloader() {
  unsigned long *a = (unsigned long *)BOOT_DOUBLE_TAP_ADDRESS;
  *a = DOUBLE_TAP_MAGIC;
  NVIC_SystemReset();
}

// STUB
void RunCommands(char *CommandLineIN) {
  char CommandLine[1024];
  char arguments[16][64];

  memset(CommandLine, 0, 1024);
  strncpy(CommandLine, CommandLineIN, 1023);
  memset(arguments, 0, 1024);

  char *token = strtok(CommandLine, " ");
  int index = 0;
  while (token != NULL) {
    char *destinationSlot = arguments[index];

    strncpy(destinationSlot, token, 63);
    destinationSlot[63] = '\0';

    token = strtok(NULL, " ");
    index++;
  }

  if (0 == strcmp(arguments[0], "set")) {

    if (0 == strcmp(arguments[1], "telemetry_rate")) {
      Serial.print("> Set Telemetry Update Rate: ");
      Serial.println(arguments[2]);
      SetTelemUpdateRate(strtol(arguments[2], 0, 10));
      return;
    }

    if (0 == strcmp(arguments[1], "telemetry_blackbox_mode")) {
      Serial.print("> Set Telemetry Blackbox Mode: ");
      Serial.println(arguments[2]);
      SetTelemetryBlackBoxMode(strtol(arguments[2], 0, 10));
      return;
    }

    if (0 == strcmp(arguments[1], "telemetry_while_disarmed")) {
      Serial.print("> Set Telemetry While Disarmed: ");
      Serial.println(arguments[2]);
      SetTelemWhileDisarmed(strtol(arguments[2], 0, 10));
      return;
    }

    if (0 == strcmp(arguments[1], "telemetry_use_fc_values")) {
      Serial.print("> Set Telemetry Use FC Values: ");
      Serial.println(arguments[2]);
      SetTelemUseFCValues(strtol(arguments[2], 0, 10));
      return;
    }

    if (0 == strcmp(arguments[1], "airr_mode")) {
      Serial.print("> Set AIRR Mode: ");
      Serial.println(arguments[2]);
      SetAirrMode(strtol(arguments[2], 0, 10));
      return;
    }

    if (0 == strcmp(arguments[1], "osd_rate")) {
      Serial.print("> Set OSD Update Rate: ");
      Serial.println(arguments[2]);
      SetOSDUpdateRate(strtol(arguments[2], 0, 10));
      return;
    }

    if (0 == strcmp(arguments[1], "osd_debug")) {
      Serial.print("> Set OSD Debug Mode: ");
      Serial.println(arguments[2]);
      SetOSDDebugMode(strtol(arguments[2], 0, 10));
      return;
    }

    if (0 == strcmp(arguments[1], "osd_lipo_offset")) {
      float Offset = strtof(arguments[2], 0);
      Offset = roundf(Offset * 10.0f) / 10.0f;
      if (-10.0 <= Offset <= 10.0) {
        Serial.print("> Set OSD LiPo Offset: ");
        Serial.println(arguments[2]);
        SetOSDLipoOffset(Offset);
      } else {
        Serial.println(
            "> Set OSD LiPo Offset: Specified Offset Out Of Bounds! ");
      }
      return;
    }

    if (0 == strcmp(arguments[1], "hp_drive")) {
      Serial.print("> Set High Power Drive to ");
      Serial.println(arguments[2]);
      SetHPDriveTime(strtol(arguments[2], 0, 10));
      return;
    }

    if (0 == strcmp(arguments[1], "system_channel")) {
      /*
      bool Failed = SetSystemChannel(strtol(arguments[2],0,10));
      if (Failed) {
        Serial.println("ERROR SETTING SYSTEM OVERRIDE CHANNEL")
      } else {
        Serial.print("> Set System Override Channel: ");
        Serial.println(arguments[2]);
      }*/
    }

    if (0 == strcmp(arguments[1], "ir_channel_update_rate")) {
      Serial.print("> Set IR Channel Update Rate: ");
      Serial.println(arguments[2]);
      SetIRCUpdateRate(strtol(arguments[2], 0, 10));
      return;
    }

    if (0 == strcmp(arguments[1], "poll_rc_color_toggle")) {
      Serial.print("> Set Poll RC Color Toggle: ");
      Serial.println(arguments[2]);
      PollRCForColor(strtol(arguments[2], 0, 10));
      return;
    }

    if (0 == strcmp(arguments[1], "pdb_variant_b")) {
      Serial.print("> Set PDB Variant Override: ");
      Serial.println(arguments[2]);
      SetPDBVaraint(strtol(arguments[2], 0, 10));
      return;
    }

    /* type ------ CAMERA TYPE
    iVar10 = strcmp(CommandLineArg2,DAT_0000b28c);
    if (iVar10 == 0) {
      printl(DAT_0000b288,DAT_0000b290);
      uVar3 = strtol(auStack_3b0,0,10);
      FUN_0000a098(uVar3);
      return 0;
    }*/

    if (0 == strcmp(arguments[1], "diagnostics_override")) {
      Serial.print("> Set Diagnostics Warnings Override: ");
      Serial.println(arguments[2]);
      SetDiagWarnOveride(strtol(arguments[2], 0, 10));
      return;
    }

    Serial.print(" Unknown EC parameter: ");
    Serial.println(arguments[1]);
  } else if (0 == strcmp(arguments[0], "bootloader")) {
    jumpToBootloader();
  } else if (0 == strcmp(arguments[0], "reset")) {
    NVIC_SystemReset();
  } else {
    // NEEDS THE REST HERE (TODO BEFORE: GET DAN MSGS WORKING)
  }
}

// STUB
void UpdateDroneState() {
  char CommandLine[1024];
  /*
  if ((((*DAT_0000c820 != 0) && (*DAT_0000c824 == 0)) && (*DAT_0000c828 != 0))
  && (16 < g_HeartBeatCount)) { *DAT_0000c824 = '\x01'; FUN_00006558();
  }
  */
  int lastUpdateTime = g_LastDroneStateUpdateTime;
  int droneMode = g_DroneMode;
  if (lastUpdateTime == 0) {
    g_LastDroneStateUpdateTime = micros();
  } else {
    int CurrentTime = micros();
    g_DeltaTime = CurrentTime - g_LastDroneStateUpdateTime;
    g_LastDroneStateUpdateTime = CurrentTime;
    if (500000 < (CurrentTime - g_LastHeartBeatTime)) {
      g_LastHeartBeatTime = CurrentTime;
      g_HeartBeatCount++;
      digitalWrite(LED_PIN, !digitalRead(LED_PIN));
      if (droneMode == FAILSAFED) {
        FailsafeDrone();
      } else if (droneMode == REVIVED) {
        tone(BUZZER_PIN, 4000, 100);
        ReviveSystem();
      } else if (droneMode == KILLED) {
        KillSystem();
      }
    }
  }
  if (g_PollFCARM != 0) {
    if ((g_flightModeFlags & 0xfffffbff) == 1) {
      if (g_DroneArmed == 0) {
        g_DroneArmed = 1;
        SetDroneMode(ARMED);
      }
    } else if (g_flightModeFlags == 0x200) {
      if (g_DroneArmed != 0) {
        g_DroneArmed = 0;
        SetDroneMode(FAILSAFED);
      }
    } else {
      if ((g_flightModeFlags == 0) || (g_DroneArmed != 0)) {
        g_DroneArmed = 0;
        SetDroneMode(DISARMED);
      }
    }
  }
  if (droneMode != ARMED) {
    int CurrentTime = millis();
    if (!digitalRead(USER_BUTTON) && !g_userButtonDown) {
      g_userButtonDown = true;
      g_userButtonDownAt = CurrentTime;
    } else if (g_userButtonDown && digitalRead(USER_BUTTON) &&
               200 < (CurrentTime -
                      g_userButtonDownAt)) { // The time here needs to be
                                             // checked, I just guessed.
      g_userButtonDown = false;
      LEDColorAdvance();
    }
  }

  if (g_HPDriveTime < millis()) {
    digitalWrite(18, 0);
    g_HPDriveTime = 0xffffffff;
  }

  if (g_PollRcForColor != 0 && droneMode == DISARMED) {
    /*
    if (*(ushort *)(DAT_0000c864 + 10) < 1001) {
      if ((*(ushort *)(DAT_0000c864 + 10) != 1000) && (*DAT_0000c868 != 0)) {
        *DAT_0000c868 = 0;
      }
    } else if (*DAT_0000c868 == 0) {
      *DAT_0000c868 = '\x01';
      FUN_0000a714(uVar6);
      LEDColorAdvance();
    }
    */
  }

  int CommandState = g_CommandState;
  if (g_CommandState == 1) {
    if (0 < Serial.available()) {
      GetSerialInputBuffer(CommandLine);
      Serial.println(CommandLine);
      g_CommandState = 2;
      RunCommands(CommandLine);
    }
  } else {
    if (CommandState == 0) {
      Serial.print(F(">> "));
    }
    g_CommandState = CommandState == 0;
  }
  /*
   *DAT_0000c888 = *VXTChannelNumber;
   */
}

// STUB
void IRCUpdate() {
  int uVar1;

  int CurrentTime = millis();
  int LastUpdatedTime = g_LastIRCUpdateTime;
  int LastTimeCheck = g_LastIRCUpdateTimeCheck;
  g_LastIRCUpdateTimeCheck = CurrentTime;
  if (LastTimeCheck < LastUpdatedTime) {
    return;
  }
  if (g_IRCUpdateRate <= (LastTimeCheck - LastUpdatedTime)) {
    g_LastIRCUpdateTime = CurrentTime;
    if (g_IRCDisabled) {
      uVar1 = g_VTXChannelNumber;
    } else {
      uVar1 = 0;
    }
    /*
    memset(auStack_834,0, 2090);
    local_832 = 0x60;
    local_830 = *DAT_0000761c;
    local_831 = local_830 & 0xf ^ 0x70;
    local_82f = uVar1;
    SendDANmsgToIRC(auStack_834,1);
    */
  }
}

byte CheckDiagEntry(DiagnosticsEntry *StartingEntry, int count, int showOnOSD) {
  uint8_t CurrentBlockStat;
  DiagnosticsEntry *pDVar2;
  DiagnosticsEntry *CurrentEntry;
  char *ErrorText;

  pDVar2 = StartingEntry;
  do {
    if (CurrentEntry == StartingEntry + count) {
      return 0;
    }
    CurrentBlockStat = CurrentEntry->status;
    pDVar2 = CurrentEntry + 1;
  } while (CurrentBlockStat == 0);
  ErrorText = CurrentEntry->Errormsg;
  PrintWithMillisLog("Diagnostics Fault Found: %s", ErrorText);
  if (showOnOSD != 0) {
    snprintf(g_CurrentDiagFault, 0x20, "%s", ErrorText);
    // FUN_000069c4(ErrorText);
    g_OSDNeedToDisplayWarnings = 1;
  }
  return CurrentBlockStat;
}

int CheckDiags(int param_1, int showOnOSD) {
  char cVar1;
  int iVar2;
  int iVar3;
  int iVar4;
  int iVar5;
  int iVar6;
  int iVar7;
  int iVar8;
  int iVar9;
  int iVar10;
  int iVar11;
  String puVar12;

  Serial.println(F("Diagnostics: Generating Fault Report..."));
  iVar2 = CheckDiagEntry(OSDDiag, 3, showOnOSD);
  if ((iVar2 != 1) || (param_1 == 0)) {
    iVar3 = CheckDiagEntry(CTLDiag, 4, showOnOSD);
    if ((iVar2 + iVar3 == 0) || (param_1 == 0)) {
      iVar4 = CheckDiagEntry(VTXDiag, 3, showOnOSD);
      iVar4 = iVar2 + iVar3 + iVar4;
      if ((iVar4 == 0) || (param_1 == 0)) {
        iVar2 = CheckDiagEntry(FCDiag, 7, showOnOSD);
        iVar4 = iVar4 + iVar2;
        if ((iVar4 == 0) || (param_1 == 0)) {
          iVar2 = CheckDiagEntry(LEDCDiag, 3, showOnOSD);
          iVar4 = iVar4 + iVar2;
          if ((iVar4 == 0) || (param_1 == 0)) {
            iVar2 = CheckDiagEntry(IMUDiag, 2, showOnOSD);
            iVar4 = iVar4 + iVar2;
            if ((iVar4 == 0) || (param_1 == 0)) {
              iVar2 = CheckDiagEntry(CamDiag, 2, showOnOSD);
              iVar4 = iVar4 + iVar2;
              if ((iVar4 == 0) || (param_1 == 0)) {
                iVar2 = CheckDiagEntry(IRCDiag, 6, showOnOSD);
                iVar4 = iVar4 + iVar2;
                if ((iVar4 == 0) || (param_1 == 0)) {
                  iVar2 = CheckDiagEntry(BaroDiag, 2, showOnOSD);
                  if (iVar4 + iVar2 == 0) {
                    Serial.println(F("Diagnostics: No Faults"));
                    strcpy(g_CurrentDiagFault, "OK");
                    // FUN_000069c4(PTR_s_OK_0001e48f + 4_0000688c);
                    g_OSDNeedToDisplayWarnings = 1;
                    cVar1 = '\0';
                    goto LAB_0000682a;
                  }
                  if (param_1 == 0) {
                    Serial.println(F("Diagnostics: Main Faults Found"));
                    iVar2 = CheckDiagEntry(MMCDiag, 3, 0);
                    iVar3 = CheckDiagEntry(FCM_ADCDiag, 2, 0);
                    iVar4 = CheckDiagEntry(VBATDiag, 2, 0);
                    iVar5 = CheckDiagEntry(V12Diag, 2, 0);
                    iVar6 = CheckDiagEntry(PDB_ADC, 2, 0);
                    iVar7 = CheckDiagEntry(QSPIDiag, 3, 0);
                    iVar8 = CheckDiagEntry(EPROMDiag, 2, 0);
                    iVar9 = CheckDiagEntry(RuncamDiag, 2, 0);
                    iVar10 = CheckDiagEntry(SECDiag, 2, 0);
                    iVar11 = CheckDiagEntry(AngleDiag, 3, 0);
                    puVar12 = F("Diagnostics: No Secondary Faults");
                    if (iVar11 + iVar2 + iVar3 + iVar4 + iVar5 + iVar6 + iVar7 +
                            iVar8 + iVar9 + iVar10 !=
                        0) {
                      puVar12 = F("Diagnostics: Secondary Faults Found");
                    }
                    iVar2 = Serial.println(puVar12);
                    return iVar2;
                  }
                }
              }
            }
          }
        }
      }
    }
  }
  cVar1 = -1;
LAB_0000682a:
  return (int)cVar1;
}
// STUB
void DiagnosticsTimoutChecks() {
  int iVar4;

  if (g_diagnosticsChecked == 0) {
    int CurrentTime = millis();
    if (g_DiagnosticsPreChecktime <=
        (CurrentTime - g_LastDiagnosticsUpdateTime)) {
      Serial.println(F("Diagnostics: Reached Pre-Check Time"));
      g_LastDiagnosticsUpdateTime = CurrentTime;
      iVar4 = CheckDiags(1, 0);
      if (iVar4 == 0) {
        g_DiagnosticsInitCheckTime = 0;
      }
    }
    if (g_DiagnosticsInitCheckTime <=
        (CurrentTime - g_DiagnosticsStartUpTime)) {
      Serial.println(F("Diagnostics: Reached Initialization Check Time"));
      g_diagnosticsChecked = 1;
      g_DiagnosticsStartUpTime = CurrentTime;
      g_diagnosticsChecked = 1;
      CheckDiags(1, 1);
    }
  }
}

void CheckOSDLos() {
  int iVar2;
  uint8_t bVar3;

  iVar2 = digitalRead(10);
  if (iVar2 == 0) {
    /*
    if (*DAT_000086d4 != '\0') {
      *DAT_000086d4 = '\0';
      if (*DAT_000086dc != '\0') {
        FUN_00006924(0x10);
      }
    }*/
    bVar3 = 0;
  } else {
    /*
    if (*DAT_000086d4 == '\0') {
      *DAT_000086d4 = '\x01';
      if (*DAT_000086dc != '\0') {
        FUN_00006924(0xf);
      }
    }*/
    bVar3 = 1;
  }
  OSDDiag[2].status = bVar3;
  return;
}

void UpdateOSD() {
  if (g_OSDDisabled != 0) {
    return;
  }
  CheckOSDLos();
  char TextBuffer[20];
  int CurrentTime = millis();
  int OSDDebugNumber = g_OSDDebugMode;
  if ((CurrentTime - g_LastOSDUpdateTime) < g_OSDUpdateRate) {
    return;
  }
  g_LastOSDUpdateTime = CurrentTime;

  memset(TextBuffer, 0, 20);

  if ((((OSDDebugNumber != 1) && (g_DroneMode != ARMED)) &&
       (g_OSDNeedToDisplayWarnings != 0)) &&
      (g_OSDDiagWarnOveride == 0)) {
    Serial.println(F("OSD: Displaying Warnings"));
    g_OSDNeedToDisplayWarnings = 0;
    memset(TextBuffer, 0, 20);

    snprintf(TextBuffer, 20, "%s", g_CurrentDiagFault);
    /*
    int res = FUN_000198bc(currentDiagFault,"OK");
    if (res == 0) {
      uVar10 = 3;
    }
    else {
      uVar10 = 15;
    }
    FUN_000086e0(uVar10,0,6,TextBuffer);
    */
  }

  if (g_lastOSDDebugMode != g_OSDDebugMode) {
    g_lastOSDDebugMode = g_OSDDebugMode;
    osd.clearScreen();
  }

  /*
  if ((*DAT_00008968 == 0) && ((uint)*DAT_00008974 <= (g_HeartBeatCount >> 1) -
  *DAT_00008970)) { *DAT_00008968 = '\x01'; *DAT_00008970 = 0; *DAT_00008974 =
  0; osd.clearScreen();
  }
  */

  g_OSDVoltage = g_currentLiPoVolts + g_OSDLiPoOffset;

  memset(TextBuffer, 0, 20);
  if (g_OSDDisplayVolts == 1) {
    snprintf(TextBuffer, 20, "%.1f  ", (double)g_OSDVoltage);
  }
  osd.print(TextBuffer, 0, 11, 0, 0);
  int DisplayMode = g_OSDDebugMode;
  if (DisplayMode != OSD_NONE) {

    if (DisplayMode == OSD_RACE) {
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d ", g_VTXChannelNumber);
      osd.print(TextBuffer, 2, 11, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d ", g_FCRateSetting + 1);
      osd.print(TextBuffer, 6, 11, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_RSSI);
      osd.print(TextBuffer, 15, 11, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_DroneHealth);
      osd.print(TextBuffer, 20, 11, 0, 0);
    } else {
      if (DisplayMode != OSD_DEBUG)
        return;

      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%.1f ", (double)g_OSDVoltage);
      osd.print(TextBuffer, 0, 11, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%s", g_RaceStatus);
      osd.print(TextBuffer, 0, 1, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ",
               g_HeartBeatCount >> 1); // divides by 2 to get seconds
      osd.print(TextBuffer, 0, 10, 0, 0);
      /*
      memset(TextBuffer,0,20);
      snprintf(TextBuffer,20,"%d    ",*DAT_00008c94);
      osd.print(TextBuffer,0,9,0,0);
      */
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%.2f", (double)g_telemetryRollAttitude);
      osd.print(TextBuffer, 0, 8, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%.2f ", (double)g_telemetryPitchAttitude);
      osd.print(TextBuffer, 0, 7, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", (int)g_telemetryYawAttitude);
      osd.print(TextBuffer, 0, 6, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%u    ", g_telemetryMotorStates[0]);
      osd.print(TextBuffer, 0, 2, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%u    ", g_telemetryMotorStates[1]);
      osd.print(TextBuffer, 0, 3, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%u    ", g_telemetryMotorStates[2]);
      osd.print(TextBuffer, 0, 4, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_telemetryMotorStates[3]);
      osd.print(TextBuffer, 0, 5, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_telemetryRcChannelData[0]);
      osd.print(TextBuffer, 6, 11, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_telemetryRcChannelData[1]);
      osd.print(TextBuffer, 6, 10, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_telemetryRcChannelData[2]);
      osd.print(TextBuffer, 6, 9, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_telemetryRcChannelData[3]);
      osd.print(TextBuffer, 6, 8, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_telemetryRcChannelData[4]);
      osd.print(TextBuffer, 6, 7, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_telemetryRcChannelData[5]);
      osd.print(TextBuffer, 6, 6, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_telemetryRcChannelData[6]);
      osd.print(TextBuffer, 6, 5, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_telemetryRcChannelData[7]);
      osd.print(TextBuffer, 6, 4, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "%d    ", g_DeltaTime);
      osd.print(TextBuffer, 6, 2, 0, 0);
      /*
      memset(TextBuffer,0,20);
      snprintf(TextBuffer,20,"%s      ",DebugError);
      osd.print(TextBuffer,12,2,0,0);
      */
      memset(TextBuffer, 0, 20);
      if (g_DroneMode == DISARMED) {
        strcpy(TextBuffer, "DISARMED    ");
      } else if (g_DroneMode == ARMED) {
        strcpy(TextBuffer, "ARMED    ");
      } else if (g_DroneMode == KILLED) {
        strcpy(TextBuffer, "KILLED    ");
      } else if (g_DroneMode == REVIVED) {
        strcpy(TextBuffer, "REVIVED    ");
      } else if (g_DroneMode == FAILSAFED) {
        strcpy(TextBuffer, "FAILSAFED    ");
      } else {
        strcpy(TextBuffer, "UNDEFINED    ");
      }
      osd.print(TextBuffer, 12, 3, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "CTRL: %d      ", g_CurrentControlState);
      osd.print(TextBuffer, 12, 4, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "FC: %d      ", g_flightModeFlags);
      osd.print(TextBuffer, 12, 5, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "CHANNEL: %d      ", g_VTXChannelNumber);
      osd.print(TextBuffer, 12, 6, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "RATE: %d      ", g_FCRateSetting + 1);
      osd.print(TextBuffer, 12, 7, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "BUTTON: %d      ", g_userButtonDown);
      osd.print(TextBuffer, 12, 8, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "FW: %d,%d,%d     ", 21, g_IRCVersion,
               g_LEDCVersion);
      osd.print(TextBuffer, 12, 9, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "RSSI: %d      ", g_RSSI);
      osd.print(TextBuffer, 12, 10, 0, 0);
      memset(TextBuffer, 0, 20);
      snprintf(TextBuffer, 20, "HEALTH: %d      ", g_DroneHealth);
      osd.print(TextBuffer, 12, 11, 0, 0);
    }
  }
}

// This might be a shortcut? needs double checking
void AskForTelemPacketByType(uint8_t Type) { sendMSPRequest(Type); }

void sendMSPRequest(uint8_t cmd) {
  uint8_t size = 0;
  uint8_t checksum = size ^ cmd;

  Serial1.write('$');
  Serial1.write('M');
  Serial1.write('<');
  Serial1.write(size);
  Serial1.write(cmd);
  Serial1.write(checksum);
}

// STUB
void UpdateTelem() {
  if ((g_TelemDisabled != 0) ||
      (g_TelemBlackboxMode != 0 && (g_DroneMode != ARMED))) {
    return;
  }
  /*
  if ((59 < (millis() - g_LastCTMTelemUpdateTime)) && (DAT_0000cb24 != 0)) {
    g_LastCTMTelemUpdateTime = millis();
    iVar3 = SendCTMUpdate();
  }
  */
  int CurrentTime = micros();
  if ((CurrentTime - g_lastTelemUpdate) < g_TelemUpdateRate) {
    return;
  }
  g_lastTelemUpdate = CurrentTime;

  int TelemPacketType;

  if (g_telemCycleIndex == 0) {
    TelemPacketType = 0x96;
  } else if (g_telemCycleIndex == 1) {
  LAB_0000cae6:
    if ((g_DroneMode != 2) && (g_TelemWhileDisarmed == 0))
      goto LAB_0000cafc;
    TelemPacketType = 0x68;
  } else {
    if (g_telemCycleIndex == 2) {
      if ((g_DroneMode != 2) && (g_TelemWhileDisarmed == 0))
        goto LAB_0000cafc;
    } else {
      if (g_telemCycleIndex == 3) {
        TelemPacketType = 0x69;
        goto LAB_0000cadc;
      }
      if (g_telemCycleIndex == 4)
        goto LAB_0000cae6;
      if (g_telemCycleIndex != 5)
        goto LAB_0000cafc;
    }
    TelemPacketType = 0x6c;
  }
LAB_0000cadc:
  AskForTelemPacketByType(TelemPacketType);
LAB_0000cafc:
  if (g_telemCycleIndex < 5) {
    g_telemCycleIndex++;
  } else {
    g_telemCycleIndex = 0;
  }
}

void DanUPDATE() {
  /*
  pcVar1 = DAT_00009ef4;
  if (*DAT_00009ef4 == '\0') {
    iVar7 = millis();
    puVar3 = DAT_00009efc;
    *DAT_00009ef8 = iVar7;
    if (*puVar3 <= (uint)(iVar7 - *DAT_00009f00)) {
      *DAT_00009f00 = iVar7;
      *pcVar1 = '\x01';
      AskForTelemPacketByType(3);
    }
  }
  pbVar5 = DAT_00009f20;
  iVar7 = DAT_00009f04;
  piVar4 = DAT_00009f00;
  piVar2 = DAT_00009ef8;
  if (*(char *)(DAT_00009f04 + 0x41) == '\0') {
    if (*(char *)(DAT_00009f10 + 0x41) == '\0') {
      if (((*DAT_00009f18 < 2) && (*(char *)(DAT_00009f1c + 0x41) != '\0')) &&
          (*DAT_00009f20 < 0x10)) {
        iVar8 = millis();
        iVar11 = *piVar4;
        *piVar2 = iVar8;
        if (*DAT_00009efc <= (uint)(iVar8 - iVar11)) {
          Print(Thumb)(PTR_s_Serial : _Initialization_RunCam_St_00009f24);
          *piVar4 = *piVar2;
          *pbVar5 = *pbVar5 + 1;
          FUN_00004f08();
        }
      }
    } else {
      iVar8 = millis();
      iVar11 = *piVar4;
      *piVar2 = iVar8;
      if (*DAT_00009efc <= (uint)(iVar8 - iVar11)) {
        Print(Thumb)(PTR_s_Serial : _Initialization_LEDC_Stat_00009f14);
        *piVar4 = *piVar2;
        bVar6 = *DAT_00009f0c & 0xf | 0x50;
        goto LAB_00009d5c;
      }
    }
  } else {
    iVar8 = millis();
    iVar11 = *piVar4;
    *piVar2 = iVar8;
    if (*DAT_00009efc <= (uint)(iVar8 - iVar11)) {
      Print(Thumb)(PTR_s_Serial : _Initialization_IRC_Statu_00009f08);
      *piVar4 = *piVar2;
      bVar6 = *DAT_00009f0c & 0xf | 0x70;
    LAB_00009d5c:
      DanStatusRequest(bVar6);
    }
  }
  iVar8 = DAT_00009f28;
  piVar4 = DAT_00009f00;
  piVar2 = DAT_00009ef8;
  if ((*(char *)(DAT_00009f28 + 0x41) != '\0') && (*DAT_00009f2c == '\0')) {
    iVar11 = millis();
    iVar12 = *piVar4;
    *piVar2 = iVar11;
    if (*DAT_00009efc << 1 <= (uint)(iVar11 - iVar12)) {
      Print(Thumb)(PTR_s_Serial : _Initialization_Master_Mo_00009f30);
      *piVar4 = *piVar2;
      DanStatusRequest(*DAT_00009f0c & 0xf | 0x60);
    }
  }
  */
  if (SerialCom0.available() > 0) {
    uint32_t msgChar = SerialCom0.read();
    if (msgChar == 0xffffffff) {
      return;
    }

    switch (g_CurrentMuxSet) {
    case 0:
      LEDCDANMsger.GetAndProccessDanMsgRX(msgChar & 0xff);
    case 1:
      /*
        if (*DAT_00009f18 < 2) {
          Print(Thumb)(PTR_s_Serial : _UART3_ - _RUNCAM_00009f44);
          uVar10 = DAT_00009f48;
          *(undefined1 *)(DAT_00009f1c + 0x41) = 0;
          FUN_00013fae(uVar10, uVar9 & 0xff);
        }*/
      break;
    case 2:
      IRCDANMsger.GetAndProccessDanMsgRX(msgChar & 0xff);
      break;
    case 3:
      // Printl(DAT_00009f54, PTR_s_Serial : _UART3_ - _TEST_00009f58);
      break;
    }
  }
  if (SerialCom4.available() > 0) {
    uint32_t msgChar = SerialCom4.read();
    if (msgChar == 0xffffffff) {
      return;
    }
    CTMDANMsger.GetAndProccessDanMsgRX(msgChar & 0xff);
  }
  if (SerialCom1.available() > 0) {
    uint32_t msgChar = SerialCom1.read();
    if (msgChar == 0xffffffff) {
      return;
    }
    MMCDANMsger.GetAndProccessDanMsgRX(msgChar & 0xff);
  }
  CTMDANMsger.SendPendingDanMsgs();
  MMCDANMsger.SendPendingDanMsgs();
  LEDCDANMsger.SendPendingDanMsgs();
  /*
  IRCDANMsger.SendPendingDanMsgs();
  */
  /*
  iVar8 = available(SERCOM3);
  iVar7 = 0;
  if (iVar8 != 0) {
    uVar9 = readBytes(SERCOM3);
    iVar8 = DAT_00009f70;
    if (uVar9 == 0xffffffff) {
      return -1;
    }
    iVar7 = FUN_000098b8(DAT_00009f70, uVar9 & 0xff);
    if (iVar7 == 0) {
      FUN_0000995c(iVar8);
    }
    iVar7 = DAT_00009f70;
    if (*(char *)(iVar8 + 4) == '\x06') {
      if (*(byte *)(DAT_00009f70 + 5) < 2) {
        iVar7 = FUN_00009600();
      }
      *(undefined1 *)(iVar8 + 4) = 0;
    }
  }
  return iVar7;
  */
}

void PeridoicFlashLog() { // TODO: this is unperf, need to fix that

  int CurrentTime = millis();
  int LastTick = g_FlashLogLastTick;
  if (CurrentTime < LastTick) {
    return;
  }
  int Deltatime = CurrentTime - LastTick;
  if (1000 <= Deltatime) {
    g_FlashLogLastTick = CurrentTime;
    if (g_ECBlackBoxMode != 0) {
      if (!g_logFileOpened) {
        CurrentFile = fatfs.open(F_LOG, FILE_WRITE);
        if (CurrentFile) {
          g_logFileOpened = true;
        }
      } else {
        CurrentFile.print(millis());
        CurrentFile.print(',');
        CurrentFile.print(g_adcVtxCurrentSense);
        CurrentFile.print(',');
        CurrentFile.print(g_adcCtmCurrentSense);
        CurrentFile.print(',');
        CurrentFile.print(g_adcVbatSense);
        CurrentFile.print(',');
        CurrentFile.print(g_adcSpineCurrentSense);
        CurrentFile.print(',');
        CurrentFile.print(g_adcArmLeftTopCurrent);
        CurrentFile.print(',');
        CurrentFile.print(g_adcArmLeftBottomCurrent);
        CurrentFile.print(',');
        CurrentFile.print(g_adcArmRightTopCurrent);
        CurrentFile.print(',');
        CurrentFile.print(g_adcArmRightBottomCurrent);
        CurrentFile.print(',');

        CurrentFile.print(g_telemetryMotorStates[0]);
        CurrentFile.print(',');
        CurrentFile.print(g_telemetryMotorStates[1]);
        CurrentFile.print(',');
        CurrentFile.print(g_telemetryMotorStates[2]);
        CurrentFile.print(',');
        CurrentFile.print(g_telemetryMotorStates[3]);
        CurrentFile.print(',');

        CurrentFile.print((int)g_telemetryYawAttitude);
        CurrentFile.print(',');
        CurrentFile.print((int)g_telemetryPitchAttitude);
        CurrentFile.print(',');
        CurrentFile.print((int)g_telemetryRollAttitude);
        CurrentFile.print(',');

        CurrentFile.print((double)g_imuPitch);
        CurrentFile.print(',');
        CurrentFile.print((double)g_imuRoll);
        CurrentFile.print(',');
        CurrentFile.print((double)g_imuYaw);
        CurrentFile.print(',');

        CurrentFile.print(g_adcAltitude);
        CurrentFile.print(',');

        CurrentFile.print(g_telemetryRcChannelData[0]);
        CurrentFile.print(',');
        CurrentFile.print(g_telemetryRcChannelData[1]);
        CurrentFile.print(',');
        CurrentFile.print(g_telemetryRcChannelData[2]);
        CurrentFile.print(',');
        CurrentFile.print(g_telemetryRcChannelData[3]);
        CurrentFile.print(',');
        CurrentFile.print(g_telemetryRcChannelData[4]);
        CurrentFile.print(',');
        CurrentFile.print(g_telemetryRcChannelData[5]);
        CurrentFile.print(',');
        CurrentFile.print(g_telemetryRcChannelData[6]);
        CurrentFile.print(',');
        CurrentFile.print(g_telemetryRcChannelData[7]);
        CurrentFile.print(',');
        CurrentFile.print(' ');
      }
    }
  }
  return;
}

// STUB
void loop() {
  UpdateDroneState(); // STUB
  UpdateOSD();        // STUB
  IRCUpdate();        // STUB
  UpdateTelem();      // STUB
  // ADCUpdate();
  DanUPDATE();
  DiagnosticsTimoutChecks(); // STUB
  // IMU_UPDATE();
  PeridoicFlashLog(); // DONE
  ;
}
