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
    return PCD_CommunicateWithPICC(0x0C, 0x30, &cmd, 1, bufferATQA, &bufferSize);
}

bool MFRC522::PICC_ReadCardSerial() {
    
    PCD_WriteRegister(0x0D, 0x00); // BitFramingReg: 關閉所有特殊位元處理
    // 1. 強制確保硬體處於發射狀態
    PCD_WriteRegister(0x14, 0x83); 
    PCD_WriteRegister(0x26, 0x70); // 先用最大增益測
    
    uint8_t buffer[9]; // 準備大一點的空間
    memset(buffer, 0, sizeof(buffer)); // 1. 先清空「碗」，確保沒有殘留
    
    uint8_t bufferSize = sizeof(buffer);
    
    // 1. 停止目前的任何指令，讓晶片回到 IDLE 狀態
    PCD_WriteRegister(0x01, 0x00); // CommandReg = PCD_Idle

    // 2. 清空 FIFO 緩衝區 (設定 FIFOLevelReg 的第 7 位元)
    uint8_t currentFIFO = PCD_ReadRegister(0x0A); // FIFOLevelReg
    //PCD_WriteRegister(0x0A, currentFIFO | 0x80); // FlushBuffer = 1

    PCD_WriteRegister(0x0A, 0x80); // FlushBuffer = 1

    // 3. 準備發送指令
    buffer[0] = 0x93; // PICC_CMD_SEL_CL1
    buffer[1] = 0x20; // NVB: 讀取全部位元


    sleep_us(50);
    // 4. 呼叫底層通訊：發送 buffer 前 2 byte，接收回傳到 buffer 剩餘空間
    // 注意：這裡我們讓接收也放在 buffer，但我們會從 Raw Data 去看它的偏移
    if (PCD_CommunicateWithPICC(0x0C, 0x00, buffer, 2, buffer, &bufferSize)) {
        
        // 確保 MFRC522 已經把所有的 UID Bit 都搬進 FIFO 了
         sleep_ms(1);
        // Debug用
        printf("Raw Data (Size:%d): ", bufferSize);
        for(int k=0; k<bufferSize; k++) printf("%02X ", buffer[k]);
        printf("\n");
        // ----------------------------

        if (bufferSize >= 4) {
                uid.size = 4;
                for (int i = 0; i < 4; i++) {
                    // 確保這裡的 + 是半形的，且 i 已經在 for 迴圈中定義
                    // 我們先嘗試從 buffer[1] 開始抓，因為你的 Raw Data 第一位是 20 (指令殘留)
                    uid.uidByte[i] = buffer[i+2]; 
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