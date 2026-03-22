#ifndef MFRC522_H
#define MFRC522_H

#include "pico/stdlib.h"
#include "hardware/spi.h"

class MFRC522 {
public:
    // 定義卡片 UID 的結構
    struct Uid {
        uint8_t size;
        uint8_t uidByte[10];
    };

    Uid uid;

    MFRC522(spi_inst_t *spi, uint sda, uint rst);
    void PCD_Init();


    uint8_t PCD_ReadRegister(uint8_t reg);
    bool PICC_IsNewCardPresent();
    bool PICC_ReadCardSerial();
    void PCD_WriteRegister(uint8_t reg, uint8_t value);

private:
    spi_inst_t *_spi;
    uint _sda;
    uint _rst;

    

    void PCD_AntennaOn();
    bool PCD_CommunicateWithPICC(uint8_t command, uint8_t waitIRq, uint8_t *sendData, uint8_t sendLen, uint8_t *backData = NULL, uint8_t *backLen = NULL);
};

#endif