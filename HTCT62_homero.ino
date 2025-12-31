#include <SPI.h>
#include <Wire.h>
#include <Adafruit_MLX90614.h>
#include <RadioLib.h>

#define DevCode    0   // a mérő kütyü kódszáma
//ESP32 C3--SX1262 közötti pineks HT-CT62 adatlap alapján:
#define LORA_NSS   8   // GPIO8  -> SX1262_NSS
#define LORA_DIO1  3   // GPIO3  -> SX1262_DIO1
#define LORA_RST   5   // GPIO5  -> SX1262_RST
#define LORA_BUSY  4   // GPIO4  -> SX1262_BUSY

#define LORA_SCK  10   // GPIO10 -> SX1262_SCK
#define LORA_MISO  6   // GPIO6  -> SX1262_MISO
#define LORA_MOSI  7   // GPIO7  -> SX1262_MOSI

// MLX90614 I2C lábak (HT-CT62-n szabad GPIO-k):
#define I2C_SDA    1   // GPIO1
#define I2C_SCL    2   // GPIO2

//Akku fesz mérő ADC bemenet (HT-CT62 szabad GPIO)
#define BAT_ADC_PIN 0  

// --- LoRa rádió objektum (SX1262) ---
SX1262 radio = new Module(
  LORA_NSS,                           // NSS (CS)
  LORA_DIO1,                          // DIO1
  LORA_RST,                           // RST
  LORA_BUSY                          // BUSY
);

Adafruit_MLX90614 mlx = Adafruit_MLX90614(); //MLX90614 tip obj.

float readBatteryVoltage() {//Akku fesz mérés (1/2-es osztóval)
  uint32_t mv = analogReadMilliVolts(BAT_ADC_PIN); //a fesz mV-ban
  //Ha mv=2000, akkor 4000mV az osztó előtti. Majd (2000/1000)*2=4V
  float vBat = (mv / 1000.0f) * 2.0f;
  return vBat; // Az osztó előtti fesz V-ban
}
 
void setup() {
  // C3 égetés ESP-PROG-gal és a log ott jön vissza
  Serial.begin(115200); //Tools/USB CDC On Boot=Disabled! 
    
  Wire.begin(I2C_SDA, I2C_SCL, 50000);//I2C indítás MLX90614-hoz

  if (!mlx.begin()) Serial.println(F("MLX90614 init HIBA!")); 
  
  analogReadResolution(12); //ADC config: 0..4095

  //SPI indítás HT-CT62-n: SCK=10,MISO=6,MOSI=7,NSS=8
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_NSS);

  // SX1262 init 
  //feki, bw, sf, cr 4/5, syncword 0x12, TXpw, preamb, TCXO fesz
  int16_t state=radio.begin(868.0, 125.0, 7, 5, 0x12, 12, 8, 1.7);

  if (state != RADIOLIB_ERR_NONE) {
    Serial.printf("Init failed, code %d\n", state);
    while (true) delay(1000);
  }
}

void loop() {
  double T = mlx.readObjectTempC(); // °C olvasása
  bool TValid = !isnan(T);
  
  float vBat=readBatteryVoltage(); //Akku fesz mérése 

  // Debug kiírás:
  Serial.printf("Tobj=%s °C,Vbat=%.2f V\n",
                TValid ? String(T,2).c_str():"NaN",vBat);
    
  uint8_t Tbyte; // Hőmérséklet kódolása 1 bájtba 
  if (!TValid) {
   Tbyte = 0xFF;//Érvénytelen mérés 0xFF (külön kóddal)
  } else { // clamp -10..110 közé
    if (T < -10.0) T = -10.0;
    if (T > 110.0) T = 110.0;

    // eltolás +10, majd 0.5°C lépések → szorozva 2-vel
    int t_code=(int)round((T+10.0) * 2.0);//-10°C→0,110°C→240
    Tbyte = (uint8_t)t_code;
  }
  //Akkufesz kódolás 1 bájtba (csak 3.0..4.5V között 0.1V lépés)
  int v_code = (int)round((vBat - 3.0f) * 10.0f);//3.0..4.5V→0..15
  if (v_code < 0)  v_code = 0;   // 3.0 V alatt 3.0-nak kódoljuk
  if (v_code > 15) v_code = 15;  // 4.5 V felett 4.5-nek
  uint8_t Vbyte = (uint8_t)v_code;
  
  uint8_t payload[3];//3 bájtos bináris payload
  payload[0] = DevCode; //A készülék kódszáma
  payload[1] = Tbyte;
  payload[2] = Vbyte;

  Serial.printf("Kuldott Tbyte=%u, Vbyte=%u\n", Tbyte, Vbyte);
  
  int16_t state = radio.transmit(payload, sizeof(payload));
 
  uint32_t now = millis(); //időbélyeg (ms indulástól számítva)
  if (state == RADIOLIB_ERR_NONE) {
    float ts = now / 1000.0f;
    Serial.printf("[%.3f s] Packet sent OK!\n", ts);
  } else {
    Serial.print(F("TX failed, code "));
    Serial.println(state);
  }
  delay(3000);
}
