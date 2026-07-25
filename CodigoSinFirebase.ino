#include <Wire.h>
#include <Adafruit_INA219.h>

// =====================================================
// INA219
// =====================================================
Adafruit_INA219 ina219_1(0x40); // PANEL / ENTRADA
Adafruit_INA219 ina219_2(0x44); // BANCO SUPERCAPACITORES

bool ina219_1_ok = false;
bool ina219_2_ok = false;

// =====================================================
// CONTROL CARGA Y DESCARGA
// =====================================================
const int pinOptoCarga = 18;

// DESCARGA
const int pinOptoDescarga = 27;   // LOGICA INVERTIDA
const int pinTransistor   = 25;

// =====================================================
// LEDs
// =====================================================
const int ledRojo        = 16;
const int ledVerde       = 5;
const int ledListo       = 19;
const int ledDescarga    = 13;
const int ledNoDescarga  = 14;

// =====================================================
// BOTONES
// =====================================================
const int pinBotonCarga     = 23;
const int pinBotonDescarga  = 33;

// =====================================================
// ACS712
// =====================================================
const int pinACS = 32;

const float Vref = 3.3;
const int ADCmax = 4095;

const float sensibilidad = 0.185; // ACS712-5A (codigo 05B)
float offset = 0;

// =====================================================
// ESTADOS
// =====================================================
bool cargando = false;
bool descargando = false;
bool cargaCompletaFlag = false;

// =====================================================
// ANTI-REBOTE BOTONES
// =====================================================
unsigned long lastDebounceTimeCarga = 0;
unsigned long lastDebounceTimeDescarga = 0;
const unsigned long debounceDelay = 50;

// =====================================================
// MUESTREO
// =====================================================
unsigned long lastSample = 0;
const unsigned long intervalo = 1000;
bool primeraLectura = false;

// =====================================================
// TIMEOUTS
// =====================================================
const unsigned long TIMEOUT_CARGA = 7200000;     // 2 horas
const unsigned long TIMEOUT_DESCARGA = 7200000;  // 2 horas
unsigned long inicioOperacion = 0;

// =====================================================
// DETENER CARGA
// =====================================================
void detenerCarga(String mensaje) {
  digitalWrite(pinOptoCarga, LOW);
  digitalWrite(ledRojo, LOW);
  cargando = false;
  digitalWrite(ledListo, HIGH);
  
  Serial.println();
  Serial.println("=================================");
  Serial.println(mensaje);
  Serial.println("=================================");
  Serial.println();
}

// =====================================================
// DETENER DESCARGA
// =====================================================
void detenerDescarga(String mensaje) {
  digitalWrite(pinOptoDescarga, HIGH);
  digitalWrite(pinTransistor, LOW);
  digitalWrite(ledDescarga, LOW);
  digitalWrite(ledNoDescarga, HIGH);
  descargando = false;
  digitalWrite(ledListo, HIGH);
  
  Serial.println();
  Serial.println("=================================");
  Serial.println(mensaje);
  Serial.println("=================================");
  Serial.println();
}

// =====================================================
// LED LISTO
// =====================================================
void actualizarLEDListo() {
  if (!cargando && !descargando)
    digitalWrite(ledListo, HIGH);
  else
    digitalWrite(ledListo, LOW);
}

// =====================================================
// BOTON PRESIONADO (CON ANTI-REBOTE)
// =====================================================
bool botonPresionado(int pin, unsigned long &lastTime) {
  bool currentState = digitalRead(pin);
  static bool lastStateCarga = HIGH;
  static bool lastStateDescarga = HIGH;
  
  bool &lastState = (pin == pinBotonCarga) ? lastStateCarga : lastStateDescarga;
  
  if (currentState == LOW && lastState == HIGH) {
    if (millis() - lastTime > debounceDelay) {
      lastTime = millis();
      lastState = currentState;
      return true;
    }
  } else if (currentState == HIGH) {
    lastState = HIGH;
  }
  return false;
}

// =====================================================
// SETUP
// =====================================================
void setup() {
  Serial.begin(115200);
  delay(1000);
  Wire.begin();

  // =====================================================
  // PINES
  // =====================================================
  pinMode(pinOptoCarga, OUTPUT);
  pinMode(pinOptoDescarga, OUTPUT);
  pinMode(pinTransistor, OUTPUT);
  pinMode(ledRojo, OUTPUT);
  pinMode(ledVerde, OUTPUT);
  pinMode(ledListo, OUTPUT);
  pinMode(ledDescarga, OUTPUT);
  pinMode(ledNoDescarga, OUTPUT);
  pinMode(pinBotonCarga, INPUT_PULLUP);
  pinMode(pinBotonDescarga, INPUT_PULLUP);

  // =====================================================
  // ESTADOS INICIALES
  // =====================================================
  digitalWrite(pinOptoCarga, LOW);
  digitalWrite(pinOptoDescarga, HIGH);
  digitalWrite(pinTransistor, LOW);
  digitalWrite(ledRojo, LOW);
  digitalWrite(ledVerde, LOW);
  digitalWrite(ledDescarga, LOW);
  digitalWrite(ledNoDescarga, HIGH);
  digitalWrite(ledListo, HIGH);

  // =====================================================
  // ACS712
  // =====================================================
  analogReadResolution(12);
  analogSetPinAttenuation(pinACS, ADC_11db);
  delay(100);

  // =====================================================
  // CALIBRACION ACS712
  // =====================================================
  float suma = 0;
  for (int i = 0; i < 200; i++) {
    suma += (float)analogRead(pinACS);
    delay(5);
  }
  offset = (suma / 200.0) * Vref / ADCmax;

  // =====================================================
  // INICIALIZAR INA219
  // =====================================================
  ina219_1_ok = ina219_1.begin();
  ina219_2_ok = ina219_2.begin();

  Serial.println("Sistema listo");
  Serial.println();
}

// =====================================================
// LOOP
// =====================================================
void loop() {
  // =====================================================
  // LECTURA DE SENSORES (siempre disponible)
  // =====================================================
  float voltajeEntrada1 = 0;
  float busVoltage2 = 0;
  float current_mA1 = 0;
  float potenciaEntrada = 0;

  if (ina219_1_ok) {
    float busVoltage1 = ina219_1.getBusVoltage_V();
    float shuntVoltage1 = ina219_1.getShuntVoltage_mV();
    current_mA1 = ina219_1.getCurrent_mA();
    potenciaEntrada = ina219_1.getPower_mW() / 1000.0;
    voltajeEntrada1 = busVoltage1 + (shuntVoltage1 / 1000.0);
  }

  if (ina219_2_ok) {
    busVoltage2 = ina219_2.getBusVoltage_V();
  }

  unsigned long now = millis();

  // =====================================================
  // BOTON CARGA
  // =====================================================
  if (botonPresionado(pinBotonCarga, lastDebounceTimeCarga)) {
    if (cargando) {
      detenerCarga("Carga pausada");
    } else if (cargaCompletaFlag) {
      Serial.println();
      Serial.println("Carga ya completada. Presione DESCARGA.");
      Serial.println();
    } else if (!descargando) {
      digitalWrite(pinOptoCarga, HIGH);
      digitalWrite(ledRojo, HIGH);
      digitalWrite(ledVerde, LOW);
      digitalWrite(ledListo, LOW);
      cargando = true;
      descargando = false;
      cargaCompletaFlag = false;
      inicioOperacion = millis();
      primeraLectura = true;
      lastSample = 0;
      
      Serial.println();
      Serial.println("Iniciando carga");
      Serial.println();
    }
    actualizarLEDListo();
  }

  // =====================================================
  // BOTON DESCARGA
  // =====================================================
  if (botonPresionado(pinBotonDescarga, lastDebounceTimeDescarga)) {
    if (descargando) {
      detenerDescarga("Descarga pausada");
    } else if (!cargando) {
      digitalWrite(pinOptoDescarga, LOW);
      digitalWrite(pinTransistor, HIGH);
      digitalWrite(ledDescarga, HIGH);
      digitalWrite(ledNoDescarga, LOW);
      digitalWrite(ledVerde, LOW);
      digitalWrite(ledListo, LOW);
      descargando = true;
      cargando = false;
      cargaCompletaFlag = false;
      inicioOperacion = millis();
      primeraLectura = true;
      lastSample = 0;
      
      Serial.println();
      Serial.println("Iniciando descarga");
      Serial.println();
    }
    actualizarLEDListo();
  }

  // =====================================================
  // DETECCION BANCO DESCONECTADO
  // =====================================================
  if (cargando) {
    if (current_mA1 < 3.0 && busVoltage2 < 0.2 && millis() - inicioOperacion > 5000) {
      detenerCarga("ERROR: Supercapacitor desconectado");
      actualizarLEDListo();
      delay(5);
      return;
    }
  }

  // =====================================================
  // TIMEOUTS
  // =====================================================
  if (inicioOperacion > 0) {
    if (cargando && (now - inicioOperacion > TIMEOUT_CARGA)) {
      detenerCarga("Timeout carga (2 horas)");
    }
    if (descargando && (now - inicioOperacion > TIMEOUT_DESCARGA)) {
      detenerDescarga("Timeout descarga (2 horas)");
    }
  }

  // =====================================================
  // MUESTREO
  // =====================================================
  if (primeraLectura || (now - lastSample >= intervalo)) {
    lastSample = now;
    primeraLectura = false;

    // =====================================================
    // CARGA
    // =====================================================
    if (cargando) {
      Serial.println("----- CARGA -----");
      Serial.print("Voltaje entrada: ");
      Serial.print(voltajeEntrada1, 3);
      Serial.println(" V");
      
      Serial.print("Corriente entrada: ");
      Serial.print(current_mA1, 2);
      Serial.println(" mA");
      
      Serial.print("Potencia entrada: ");
      Serial.print(potenciaEntrada, 3);
      Serial.println(" W");
      
      Serial.print("Voltaje banco: ");
      Serial.print(busVoltage2, 3);
      Serial.println(" V");
      
      Serial.println("-----------------");
      Serial.println();

      // LIMITE DE CARGA (5.5V para supercapacitores)
      if (busVoltage2 >= 5.6) {
        detenerCarga("Carga completa");
        digitalWrite(ledVerde, HIGH);
        digitalWrite(ledListo, HIGH);
        cargaCompletaFlag = true;
      }
    }

    // =====================================================
    // DESCARGA
    // =====================================================
    if (descargando) {
      float sumaACS = 0;
      for (int i = 0; i < 50; i++) {
        sumaACS += (float)analogRead(pinACS);
      }
      float lectura = sumaACS / 50.0;
      float voltajeACS = (lectura / ADCmax) * Vref;
      float corrienteACS_A = (voltajeACS - offset) / sensibilidad;
      float corrienteACS_mA = corrienteACS_A * 1000.0;
      float potencia = busVoltage2 * corrienteACS_A;

      Serial.println("----- DESCARGA -----");

      Serial.print("Voltaje del Supercapacitor: ");
      Serial.print(busVoltage2, 3);
      Serial.println(" V");
      
      Serial.print("Corriente ACS712: ");
      Serial.print(corrienteACS_mA, 2);
      Serial.println(" mA");
      
      Serial.print("Potencia descarga: ");
      Serial.print(potencia, 3);
      Serial.println(" W");
      
      Serial.println("--------------------");
      Serial.println();

      // LIMITE DE DESCARGA (0.11V para supercapacitores)
      if (busVoltage2 <= 2.7) {
        detenerDescarga("Descarga completada");
        digitalWrite(ledListo, HIGH);
      }
    }

    actualizarLEDListo();
  }

  delay(5);
}