#include "MFRC522.h"
#include <string.h>
#include <stdio.h>

MFRC522::MFRC522(spi_inst_t *spi, uint sda, uint rst) : _spi(spi), _sda(sda), _rst(rst) {
    gpio_init(_sda);
    gpio_set_dir(_sda, GPIO_OUT);
    gpio_put(_sda, 1);
    gpio_init(_rst);
    gpio_set_dir(_rst, GPIO_OUT);
    gpio_put(_rst, 1);
}

void MFRC522::PCD_WriteRegister(uint8_t reg, uint8_t value) {
    uint8_t buf[2] = {(uint8_t)((reg << 1) & 0x7E), value};
    gpio_put(_sda, 0);
    spi_write_blocking(_spi, buf, 2);
    gpio_put(_sda, 1);
}

uint8_t MFRC522::PCD_ReadRegister(uint8_t reg) {
    uint8_t addr = ((reg << 1) & 0x7E) | 0x80;
    uint8_t val;
    gpio_put(_sda, 0);
    spi_write_blocking(_spi, &addr, 1);
    spi_read_blocking(_spi, 0, &val, 1);
    gpio_put(_sda, 1);
    return val;
}

void MFRC522::PCD_Init() {
    gpio_put(_rst, 0); sleep_ms(1); gpio_put(_rst, 1); sleep_ms(50); // 硬體重置
    PCD_WriteRegister(0x01, 0x0F); // SoftReset
    sleep_ms(50);
    PCD_WriteRegister(0x2A, 0x8D); // TModeReg
    PCD_WriteRegister(0x2B, 0x3E); // TPrescalerReg
    PCD_WriteRegister(0x2D, 30);   // TReloadRegL
    PCD_WriteRegister(0x2C, 0);    // TReloadRegH
    PCD_WriteRegister(0x15, 0x40); // TxASKReg
    PCD_WriteRegister(0x11, 0x3D); // ModeReg
    PCD_WriteRegister(0x26, 0x70); // RFCfgReg: 將天線增益(Gain)設為最大 (48dB)
    PCD_AntennaOn();
}

void MFRC522::PCD_AntennaOn() {
    uint8_t value = PCD_ReadRegister(0x14);
    if (!(value & 0x03)) PCD_WriteRegister(0x14, value | 0x03);
}

bool MFRC522::PICC_IsNewCardPresent() {
    uint8_t bufferATQA[2];
    uint8_t bufferSize = sizeof(bufferATQA);
    uint8_t cmd = 0x26; // REQA
    // 清除 FIFO 與中斷標誌
    PCD_WriteRegister(0x01, 0x00); // Idle
    PCD_WriteRegister(0x04, 0x7F); // Clear IRQ
    PCD_WriteRegister(0x0A, 0x80); // Flush FIFO
    bool status = PCD_CommunicateWithPICC(0x0C, 0x30, &cmd, 1, bufferATQA, &bufferSize);

    printf("ATQA Size: %d, Data: %02X %02X\n", bufferSize, bufferATQA[0], bufferATQA[1]);

    if (bufferSize == 2) {
        // 1. 排除純雜訊 (01 01)
        if (bufferATQA[0] == bufferATQA[1]) return false;

        // 2. 捕捉關鍵訊號 (只要尾數是 29，或是 00 開頭)
        if (bufferATQA[1] == 0x29 || bufferATQA[0] == 0x00) {
            printf("🎯 捕捉到有效特徵: %02X %02X，強制啟動讀取...\n", bufferATQA[0], bufferATQA[1]);
            return true; 
        }
    }
    return false;
}

bool MFRC522::PICC_ReadCardSerial() {
    // 1. 基本重置與清空
    PCD_WriteRegister(0x01, 0x00); // PCD_Idle
    PCD_WriteRegister(0x0A, 0x80); // Flush FIFO
    PCD_WriteRegister(0x0D, 0x00); // BitFramingReg: 清除所有特殊位元
    
    uint8_t buffer[9]; 
    uint8_t bufferSize = sizeof(buffer);
    
    // 2. 準備標準的 Anti-collision 指令 (ISO14443A)
    buffer[0] = 0x93; // PICC_CMD_SEL_CL1
    buffer[1] = 0x20; // NVB: 7位元全部讀取 (全選)

    // 3. 執行通訊 (使用 Transceive 指令 0x0C)
    // 我們發送 2 byte (0x93, 0x20)，期待收到 UID (4-5 bytes) + BCC
    if (PCD_CommunicateWithPICC(0x0C, 0x00, buffer, 2, buffer, &bufferSize)) {
        
        // Debug: 如果想看數據，先讀完再印
        /*
        printf("UID Raw(%d): ", bufferSize);
        for(int k=0; k<bufferSize; k++) printf("%02X ", buffer[k]);
        printf("\n");
        */

        // 4. 檢查回傳長度 (UID 通常是 4 byte，加上 1 byte Checksum)
        if (bufferSize >= 4) {
            uid.size = 4;
            for (int i = 0; i < 4; i++) {
                uid.uidByte[i] = buffer[i]; // 注意：通常是從 index 0 開始
            }
            return true;
        }
    }
    return false;
}

bool MFRC522::PCD_CommunicateWithPICC(uint8_t command, uint8_t waitIRq, uint8_t *sendData, uint8_t sendLen, uint8_t *backData, uint8_t *backLen) {
    PCD_WriteRegister(0x02, waitIRq | 0x80); // CommIEnReg
    PCD_WriteRegister(0x04, 0x7F);           // Clear IRQ
    PCD_WriteRegister(0x0A, 0x80);           // Flush FIFO
    PCD_WriteRegister(0x01, 0x00);           // Idle
    for (int i = 0; i < sendLen; i++) PCD_WriteRegister(0x09, sendData[i]); // Write to FIFO
    PCD_WriteRegister(0x01, command);        // Execute Command
    if (command == 0x0C) PCD_WriteRegister(0x0D, PCD_ReadRegister(0x0D) | 0x80); // BitFraming (StartSend)
    
    // 等待回應或逾時
    int i = 2000;
    while (i > 0) {
        uint8_t n = PCD_ReadRegister(0x04);
        if (n & waitIRq) break;
        if (n & 0x01) return false; // Timer IRQ (Timeout)
        i--;
    }
    if (i == 0) return false;

    if (backData && backLen) {
        uint8_t n = PCD_ReadRegister(0x07); // FIFOLevelReg
        if (n < *backLen) *backLen = n;
        for (int j = 0; j < *backLen; j++) backData[j] = PCD_ReadRegister(0x09);
    }
    return true;
}