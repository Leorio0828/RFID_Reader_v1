#include "pico/stdlib.h"
#include "hardware/pwm.h"
#include <string>
#include <map>
#include <cmath>
#include <vector>
#include "main.h"
#include "scoreLibrary.h"
#include "hardware/spi.h"
#include "MFRC522.h"

//test 260319 20:49

#define SPI_PORT spi0

enum State
{
    STATE_IDLE, //0
    STATE_READ_CARD, //1
    STATE_PLAY_MUSIC, //2
    STATE_STOP, //3

    STATE_MAX


};

// 訂定接腳
// 蜂鳴器
    const uint BUZZER_PIN = 14;
    // SPI1 核心訊號腳位
    
    const uint SPI_MISO_PIN = 16; // Pico Pin 21: SPI1 RX (只能進) 綠
    const uint SPI_SCK_PIN = 6;  // Pico Pin 9: SPI1 SCLK (時脈同步) 紫
    const uint SPI_MOSI_PIN = 19; // Pico Pin 25: SPI1 TX (只能出) 藍

    // 數位控制腳位
    const uint RF_CS_PIN = 21;  // Pico Pin 27: Chip Select (選取模組) 灰
    const uint RF_RST_PIN = 0; // Pico Pin 1: Reset (重置控制) 橙

    // --- 系統指示與輸出 ---
    const uint LED_PIN = 25; // Pico 2W 內建 LED 經實驗無效


// 定義節拍單位 (ms)
#define TEMPO 500 // 一拍 500ms

// 使用 vector 替代固定陣列
std::vector<Note> current_melody;

// 讀取 RC522 暫存器的函式
uint8_t mfrc522_read_reg(uint8_t reg) {
    //uint8_t buf[2];
    uint8_t addr = ((reg << 1) & 0x7E) | 0x80; 
    uint8_t read_val = 0;

    gpio_put(RF_CS_PIN, 0); 
    printf("gpio_put(RF_CS_PIN, 0)\r\n");
    // 檢查傳送是否成功
    int written = spi_write_blocking(spi0, &addr, 1);
    if (written < 1) {
        printf("❌ SPI Write Error!\n");
    }

    int read = spi_read_blocking(spi0, 0, &read_val, 1);
    if (read < 1) {
        printf("❌ SPI Read Error!\n");
    }

    gpio_put(RF_CS_PIN, 1);
    printf("gpio_put(RF_CS_PIN, 1)\r\n");
    return read_val;
}

// 檢查版本號以判定是否初始化成功
bool check_rfid_connection() {
    uint8_t reg_ver = mfrc522_read_reg(0x37); // 0x37 ： VersionReg 地址
    if (reg_ver == 0x00 || reg_ver == 0xFF) {
        printf("ver 0x%02X, ❌ RFID 模組連線失敗！請檢查接線。\n",reg_ver);
        return false;
    } else {
        printf("✅ 成功連線到 RC522！韌體版本: 0x%02X\n", reg_ver);
        return true;
    }
}


/**
 * 計算音符頻率
 * @param noteName 音名 (例如 "C", "C#", "Db")
 * @param octave    八度 (例如 4)
 * @return 頻率 (Hz)
 */
int get_freq(std::string note_name, int octave)
{
    // 定義半音距離 (以 A 為 0)
    static std::map<std::string, int> semitones = {
        {"C", -9}, {"C#", -8}, {"Db", -8}, {"D", -7}, {"D#", -6}, {"Eb", -6}, {"E", -5}, {"F", -4}, {"F#", -3}, {"Gb", -3}, {"G", -2}, {"G#", -1}, {"Ab", -1}, {"A", 0}, {"A#", 1}, {"Bb", 1}, {"B", 2}};

    // 檢查音名是否存在於 map 中
    if (semitones.find(note_name) == semitones.end())
    {
        return 0;
    }

    // 計算與 A4 (440Hz) 的半音總距離 n
    // 公式: n = (octave - 4) * 12 + 偏移量
    int n = (octave - 4) * 12 + semitones[note_name];

    // 使用公式計算頻率: freq = 440 * (2^(n/12))
    double freq = 440.0 * std::pow(2.0, (double)n / 12.0);

    return (int)std::round(freq);
}

/**
 * 解析音符字串並返回頻率
 * @param note 音符字串 (例如 "C#4", "0")
 */
int parse_note(std::string note)
{
    if (note == "R")
        return 0;

    // 拆解字串，e.g. "C#4" -> 音名為 "C#", 八度為 4
    std::string note_name = note.substr(0, note.length() - 1);
    int octave = note.back() - '0'; // 將 char 轉為 int

    return get_freq(note_name, octave);
}

// 建立一個函式來快速填入旋律
void load_melody(std::vector<std::string> notes, std::vector<float> beats)
{
    current_melody.clear(); 
    for (size_t i = 0; i < notes.size(); i++)
    {
        // notes[i] 本身就是 string，這才符合 Note的定義
        current_melody.push_back({notes[i], beats[i]}); 
    }
}

// 要演奏的樂譜

// 設定 PWM 頻率的函式
void set_buzzer_freq(uint pin, uint freq)
{
    if (freq == 0)
    {
        pwm_set_enabled(pwm_gpio_to_slice_num(pin), false);
        return;
    }
    uint slice_num = pwm_gpio_to_slice_num(pin);
    uint32_t clock_freq = 125000000; // RP2350 預設通常也是 125MHz
    uint32_t divider = clock_freq / (freq * 65536) + 1;
    uint32_t top = clock_freq / (divider * freq) - 1;

    pwm_set_clkdiv(slice_num, divider);
    pwm_set_wrap(slice_num, top);
    pwm_set_chan_level(slice_num, pwm_gpio_to_channel(pin), top / 2); // 50% 佔空比
    pwm_set_enabled(slice_num, true);
}



// 播放旋律的通用函式
void play_melody(uint buzzer_pin, uint led_pin, const std::vector<Note> &melody_to_play, uint tempo_ms)
{
    for (const auto &note : melody_to_play)
    {
        // 1. 點亮 LED (3V3 接法，給 0 亮)
        gpio_put(led_pin, 0);

        // 2. 播放音符 (如果頻率為 0 則不發聲)
        if (note.pitch != "R")
        {
            set_buzzer_freq(buzzer_pin, parse_note(note.pitch));
        }
        else
        {
            set_buzzer_freq(buzzer_pin, 0);
        }

        // 3. 持續時間
        sleep_ms(note.beats * tempo_ms);

        // 4. 熄滅 LED 並停止聲音
        gpio_put(led_pin, 1);
        set_buzzer_freq(buzzer_pin, 0);

        // 音符間的短暫停頓
        sleep_ms(50);
    }
}

// 播放核心
void play_song_by_name(std::string name, uint buzzer_pin, uint led_pin) {
    for (const auto& song : SONG_LIBRARY) {
        if (song.name == name) {
            for (const auto& note : song.notes) {
                gpio_put(led_pin, 0); // 開燈 (3V3 接法)
                set_buzzer_freq(buzzer_pin, parse_note(note.pitch));
                sleep_ms(note.beats * 500);
                
                gpio_put(led_pin, 1); // 關燈
                set_buzzer_freq(buzzer_pin, 0);
                sleep_ms(50);
            }
            return;
        }
    }
}

// 主程式從這邊開始
int main()
{



    bool bool_read_card = true; //是否要讀卡
    State STATE_CURRENT = STATE_IDLE;
    stdio_init_all();

    //初始化物件
    MFRC522 mfrc522_reader(spi0,RF_CS_PIN, RF_RST_PIN);
    // mfrc522_reader.PCD_Init(); //260326 補上初始化
    printf("--- 初始化物件完畢 ---\n");
    sleep_ms(5000); // 為了執行程式後可以開啟Serial Port監看
    
    // gpio_init(17);
    // gpio_set_dir(17, GPIO_OUT);
    // while (true) {
    // gpio_put(17, 0); // 強制拉低
    // sleep_ms(500);
    // gpio_put(17, 1); // 強制拉高
    // sleep_ms(500);
    // printf("MOSI toggling...\n");
    // }

    gpio_init(SPI_MOSI_PIN);
    gpio_set_dir(SPI_MOSI_PIN, GPIO_OUT);
    gpio_put(SPI_MOSI_PIN, 1); // 先拉高


    // --- SPI0 初始化 設定 SPI 引擎---
    // 先關閉再開啟，確保狀態乾淨
    spi_deinit(SPI_PORT);
    uint actual_baudrate = spi_init(SPI_PORT, 50 * 1000);
    spi_set_format(spi0, 
               8,              // Data bits
               SPI_CPOL_0,     // Clock Polarity: Low when idle
               SPI_CPHA_0,     // Clock Phase: Sample on leading edge
               SPI_MSB_FIRST); // Most Significant Bit First
    printf("SPI 實際鮑率設定為: %d Hz\n", actual_baudrate);
    
    gpio_set_function(SPI_MISO_PIN, GPIO_FUNC_SPI); // MISO 14
    gpio_pull_up(SPI_MISO_PIN); //強制讓這條線在空閒時保持在高電位（High）。
    gpio_set_function(SPI_SCK_PIN , GPIO_FUNC_SPI); // SCK 16
    gpio_set_function(SPI_MOSI_PIN, GPIO_FUNC_SPI); // MOSI 17
    printf("--- 初始化MISO SCK MOSI完畢 ---\n");

    // CS 腳位 用軟體控制 (GPIO)
    gpio_set_function(RF_CS_PIN, GPIO_FUNC_SIO); // 強制將腳位切換回普通 IO 模式
    gpio_init(RF_CS_PIN);
    gpio_set_dir(RF_CS_PIN, GPIO_OUT);
    gpio_put(RF_CS_PIN, 1); // 預設拉高，不選取
    printf("--- 初始化CS完畢 ---\n");

    // 強制重置 RC522 (Reset Pin)
    gpio_init(RF_RST_PIN);
    gpio_set_dir(RF_RST_PIN, GPIO_OUT); // 強制設定為輸出

    gpio_put(RF_RST_PIN , 0);
    sleep_ms(1000);
    gpio_put(RF_RST_PIN , 1);
    sleep_ms(1000);
    printf("--- 初始化RST完畢 ---\n");

    // --- buzzer 初始化 ---

    gpio_set_function(BUZZER_PIN, GPIO_FUNC_PWM);
    printf("--- 初始化Buzzer完畢 ---\n");

    // gpio_init(LED_PIN);
    // gpio_set_dir(LED_PIN, GPIO_OUT);
    // gpio_put(LED_PIN, 0); // 預設熄滅

    // --- 開機測試播放 ---
    // 以抓版本號的方式檢查連線
    if (check_rfid_connection() == true)
    {       // --- 測試：直接從庫中抓 "doremon" 來播 ---
       play_song_by_name("doraemon", BUZZER_PIN, LED_PIN);
    }
    else
    {
       // --- 測試：直接從庫中抓 "mariodie" 來播 ---
       play_song_by_name("mario_die", BUZZER_PIN, LED_PIN);
       return 0; //直接結束
    }
    
    // --- 開機測試播放 END ---


    // --- 進入等待模式 ---
    printf("--- 開始測試連線 ---\n");

    // 初始化讀到的id
    uint8_t last_uid[10] = {0}; 
    uint8_t last_uid_size = 0;  

    // 先確認mfrc522的暫存器
    uint8_t intAntenna = mfrc522_reader.PCD_ReadRegister(0x14); // 讀取天線控制暫存器
    printf("目前天線狀態暫存器 (0x14): 0x%02X\n", intAntenna);

    printf("偵測到天線未開啟 (0x80)，嘗試強制注入能量...\n");

    // 強制寫入 0x83 打開天線
    mfrc522_reader.PCD_WriteRegister(0x14, 0x83);
    // 調整增益
    mfrc522_reader.PCD_WriteRegister(0x26, 0x30);
    printf("調整增益為30dB...\n");
    

    while (bool_read_card)
    {
        if (STATE_CURRENT == STATE_IDLE)
        {
            printf("現在在STATE_IDLE內\r\n");
            // mfrc522_reader.PCD_WriteRegister(0x01, 0x0F); // 0x0F ： SoftReset
            // sleep_ms(50); // 必須等它重開機完成

            mfrc522_reader.PCD_WriteRegister(0x14, 0x83); // 重新打開天線 (不然根本沒能量)
            mfrc522_reader.PCD_WriteRegister(0x26, 0x48); // 強制重新設定最大增益
            mfrc522_reader.PCD_WriteRegister(0x01, 0x00); // 確保它是 Idle 狀態
            mfrc522_reader.PCD_WriteRegister(0x0A, 0x80); // 清空 FIFO

            if (mfrc522_reader.PICC_IsNewCardPresent()) {
                
                //sleep_ms(500);
                printf("有新卡片存在\r\n");
                sleep_ms(5);
                //sleep_ms(500);
                mfrc522_reader.PCD_WriteRegister(0x14, 0x83); //再確認打開天線
                mfrc522_reader.PCD_WriteRegister(0x0A, 0x80); // Flush FIFO
                sleep_ms(5);

                // uint8_t reg_antenna = mfrc522_reader.PCD_ReadRegister(0x14); //讀取天線狀態暫存器 0x14
                // printf("天線狀態暫存器(0x14): %02X \n", reg_antenna); //如果是 83 代表有電

                // uint8_t reg_err = mfrc522_reader.PCD_ReadRegister(0x06); // 讀取錯誤暫存器 0x06
                // printf("錯誤暫存器 (0x06): %02X\n", reg_err);

                // uint8_t reg_status = mfrc522_reader.PCD_ReadRegister(0x07); //讀取狀態暫存器 0x07
                // printf("0x07狀態2: %02X\n", reg_status);

                // if ((reg_status == 0x31)||(reg_status == 0x21))
                // {
                    if (mfrc522_reader.PICC_ReadCardSerial()) { // 雙重確認真的讀到 UID
                        printf("成功讀取！\n");
                        //印出讀到的 UID，讓你確認
                        printf("卡片 ID: %02X %02X %02X %02X\n", 
                        mfrc522_reader.uid.uidByte[0], 
                        mfrc522_reader.uid.uidByte[1],
                        mfrc522_reader.uid.uidByte[2],
                        mfrc522_reader.uid.uidByte[3]);
                        // STATE_CURRENT  = STATE_READ_CARD;
                    }
                    else
                    {
                        uint8_t reg_status = mfrc522_reader.PCD_ReadRegister(0x07); //讀取0x07暫存器
                        // printf("0x07狀態2: %02X\n", tx_status2);
                        printf("狀態 %02X 但讀取失敗，請檢查時序或增益。\r\n", reg_status);//就不會切換state
                        uint8_t reg_antenna = mfrc522_reader.PCD_ReadRegister(0x14); //讀取0x14暫存器
                        printf("天線狀態暫存器(0x14): %02X \n", reg_antenna); //如果是 83 代表有電
                        uint8_t reg_error = mfrc522_reader.PCD_ReadRegister(0x06); // ErrorReg
                        printf("錯誤暫存器 (0x06): %02X\n", reg_error);
        
                        sleep_ms(50);
                    }
                // }
                // else
                // {
                //     printf("卡片沒有被叫醒。\n");//就不會切換state
                // }
                
            }
            else
            {
                printf("找不到卡片\r\n");//就不會切換state
                sleep_ms(50);
            }
        }
        else if(STATE_CURRENT == STATE_READ_CARD)
        {
            printf("現在在STATE_READ_CARD內\r\n");
            STATE_CURRENT = STATE_PLAY_MUSIC;
        }
        else if(STATE_CURRENT == STATE_PLAY_MUSIC)
        {
            printf("現在在STATE_PLAY_MUSIC內\r\n");
            STATE_CURRENT = STATE_STOP;
        }

        else if(STATE_CURRENT == STATE_STOP)
        {
            printf("現在在STATE_STOP內\r\n");
            if (!mfrc522_reader.PICC_IsNewCardPresent()) {
            printf("卡片已移開，回到等待狀態。\n");
            STATE_CURRENT = STATE_IDLE;
        }
        }
        
    

        sleep_ms(5000); //迴圈太快 因此作必要的延遲 
    }

    printf("已跳出while\r\n");
    printf("現在的state是%d",STATE_CURRENT);

    return 0;
}