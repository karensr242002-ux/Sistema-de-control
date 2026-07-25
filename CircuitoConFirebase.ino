#include <Wire.h>
#include <Adafruit_INA219.h>
#include <WiFi.h>
#include <Firebase_ESP_Client.h>
#include "addons/TokenHelper.h"
#include "addons/RTDBHelper.h"
#include <vector>

// =====================================================
// WIFI
// =====================================================
#define WIFI_SSID "igual no vale"
#define WIFI_PASSWORD "0961003707"

// =====================================================
// FIREBASE
// =====================================================
#define API_KEY "AIzaSyB30UW6C8WTjaozxHRpV9Ue_zyBwcziT6U"
#define DATABASE_URL "https://supercapacitores-1a10e-default-rtdb.firebaseio.com"

FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig config;
bool signupOK = false;

// =====================================================
// INA219
// =====================================================
Adafruit_INA219 ina219_1(0x40);
Adafruit_INA219 ina219_2(0x44);
bool ina219_1_ok = false;
bool ina219_2_ok = false;

// =====================================================
// PINES
// =====================================================
const int pinOptoCarga = 18;
const int pinOptoDescarga = 27;
const int pinTransistor = 25;
const int ledRojo = 16;
const int ledVerde = 5;
const int ledListo = 19;
const int ledDescarga = 13;
const int ledNoDescarga = 14;
const int pinBotonCarga = 23;
const int pinBotonDescarga = 33;
const int pinACS = 32;

// =====================================================
// ACS712
// =====================================================
const float Vref = 3.3;
const int ADCmax = 4095;
const float sensibilidad = 0.185;
float offset = 0;

// =====================================================
// ESTRUCTURA PARA PUNTOS
// =====================================================
struct Punto {
    float t;
    float v_entrada;
    float v_banco;
    float i;
    float p;
};

// =====================================================
// ESTADOS
// =====================================================
bool cargando = false;
bool descargando = false;
bool cargaCompletaFlag = false;

// =====================================================
// HISTORIAL
// =====================================================
float voltajeInicialCarga = 0;
float voltajeInicialDescarga = 0;
float corrienteMaxCarga = 0;
float corrienteMaxDescarga = 0;
float potenciaMaxCarga = 0;
float potenciaMaxDescarga = 0;
std::vector<Punto> puntosPrueba;

// =====================================================
// MUESTREO
// =====================================================
unsigned long lastSample = 0;
const unsigned long intervalo = 100;
bool primeraLectura = false;
unsigned long inicioOperacion = 0;
const unsigned long TIMEOUT_CARGA = 7200000;
const unsigned long TIMEOUT_DESCARGA = 7200000;

// =====================================================
// ANTI-REBOTE
// =====================================================
unsigned long lastDebounceTimeCarga = 0;
unsigned long lastDebounceTimeDescarga = 0;
const unsigned long debounceDelay = 50;

// =====================================================
// COMANDOS
// =====================================================
unsigned long lastCommandCheck = 0;
const unsigned long COMMAND_CHECK_INTERVAL = 500;

// =====================================================
// RECONEXION WIFI (NO BLOQUEANTE)
// =====================================================
unsigned long lastWiFiAttempt = 0;
const unsigned long WIFI_ATTEMPT_INTERVAL = 5000;
bool wifiConectado = false;

// =====================================================
// VARIABLES GLOBALES PARA SENSORES
// =====================================================
float voltajeEntrada1 = 0;
float busVoltage2 = 0;
float current_mA1 = 0;
float potenciaEntrada = 0;

// =====================================================
// FUNCIONES
// =====================================================
void guardarHistorial(String tipo) {
    if (!Firebase.ready() || !signupOK) {
        Serial.println("Firebase no listo para guardar historial");
        return;
    }
    
    if (puntosPrueba.size() < 2) {
        Serial.println("No hay suficientes puntos para guardar historial");
        return;
    }
    
    String timestamp = String(millis());
    String id = timestamp + "_" + tipo;
    String ruta = "/historial/" + id;
    
    float duracion = puntosPrueba.back().t - puntosPrueba.front().t;
    if (duracion < 0.1) duracion = 1.0;
    
    float vInicial = puntosPrueba.front().v_banco;
    float vFinal = puntosPrueba.back().v_banco;
    
    float maxI = 0, maxP = 0;
    for (const auto& p : puntosPrueba) {
        if (p.i > maxI) maxI = p.i;
        if (p.p > maxP) maxP = p.p;
    }
    
    FirebaseJson json;
    json.set("tipo", tipo);
    json.set("timestamp", millis());
    json.set("voltaje_inicial", vInicial);
    json.set("voltaje_final", vFinal);
    json.set("corriente_max", maxI);
    json.set("potencia_max", maxP);
    json.set("duracion", duracion);
    json.set("estado", "COMPLETED");
    
    FirebaseJsonArray puntosArray;
    for (const auto& p : puntosPrueba) {
        FirebaseJson puntoJson;
        puntoJson.set("t", p.t);
        puntoJson.set("v_entrada", p.v_entrada);
        puntoJson.set("v_banco", p.v_banco);
        puntoJson.set("i", p.i);
        puntoJson.set("p", p.p);
        puntosArray.add(puntoJson);
    }
    json.set("puntos", puntosArray);
    
    if (Firebase.RTDB.setJSON(&fbdo, ruta, &json)) {
        Serial.println("Historial guardado: " + id + " (" + String(puntosPrueba.size()) + " puntos)");
    } else {
        Serial.print("Error guardando historial: ");
        Serial.println(fbdo.errorReason());
    }
    
    puntosPrueba.clear();
}

void detenerCarga(String mensaje) {
    if (cargando && puntosPrueba.size() > 1) {
        guardarHistorial("carga");
    }
    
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

void detenerDescarga(String mensaje) {
    if (descargando && puntosPrueba.size() > 1) {
        guardarHistorial("descarga");
    }
    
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

void actualizarLEDListo() {
    if (!cargando && !descargando)
        digitalWrite(ledListo, HIGH);
    else
        digitalWrite(ledListo, LOW);
}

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

void iniciarCargaManual() {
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
    
    puntosPrueba.clear();
    voltajeInicialCarga = busVoltage2;
    corrienteMaxCarga = 0;
    potenciaMaxCarga = 0;
    
    Serial.println();
    Serial.println("Iniciando carga");
    Serial.println();
    actualizarLEDListo();
}

void iniciarDescargaManual() {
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
    
    puntosPrueba.clear();
    voltajeInicialDescarga = busVoltage2;
    corrienteMaxDescarga = 0;
    potenciaMaxDescarga = 0;
    
    Serial.println();
    Serial.println("Iniciando descarga");
    Serial.println();
    actualizarLEDListo();
}

void enviarFirebase(float voltajeEntrada, float voltajeBanco, float corriente, float potencia, String estado) {
    if (Firebase.ready() && signupOK) {
        String ruta = "/sesion_activa";
        FirebaseJson json;
        json.set("voltaje_entrada", voltajeEntrada);
        json.set("voltaje_banco", voltajeBanco);
        json.set("corriente", corriente);
        json.set("potencia", potencia);
        json.set("estado", estado);
        Firebase.RTDB.setJSON(&fbdo, ruta, &json);
    }
}

void enviarHeartbeat() {
    if (Firebase.ready() && signupOK) {
        FirebaseJson json;
        json.set("timestamp", millis());
        json.set("status", "online");
        Firebase.RTDB.setJSON(&fbdo, "/heartbeat", &json);
    }
}

void leerComandos() {
    if (!Firebase.ready() || !signupOK) return;
    
    if (Firebase.RTDB.getBool(&fbdo, "/comandos/enviado")) {
        if (fbdo.boolData()) {
            if (Firebase.RTDB.getString(&fbdo, "/comandos/comando")) {
                String comando = fbdo.stringData();
                Serial.print("Comando recibido: ");
                Serial.println(comando);
                
                if (comando == "INICIAR_CARGA") {
                    if (cargando) {
                        detenerCarga("Carga pausada desde interfaz");
                    } else if (cargaCompletaFlag) {
                        cargaCompletaFlag = false;
                        digitalWrite(ledVerde, LOW);
                        iniciarCargaManual();
                    } else if (!descargando) {
                        iniciarCargaManual();
                    }
                }
                else if (comando == "INICIAR_DESCARGA") {
                    if (descargando) {
                        detenerDescarga("Descarga pausada desde interfaz");
                    } else if (!cargando) {
                        iniciarDescargaManual();
                    }
                }
                else if (comando == "PARAR_TODO") {
                    if (cargando) detenerCarga("Parado desde interfaz");
                    if (descargando) detenerDescarga("Parado desde interfaz");
                }
                
                Firebase.RTDB.setBool(&fbdo, "/comandos/procesado", true);
                Firebase.RTDB.setBool(&fbdo, "/comandos/enviado", false);
            }
        }
    }
}

// =====================================================
// CONEXION WIFI NO BLOQUEANTE
// =====================================================
void conectarWiFiNoBloqueante() {
    if (WiFi.status() != WL_CONNECTED && !wifiConectado) {
        if (millis() - lastWiFiAttempt > WIFI_ATTEMPT_INTERVAL) {
            lastWiFiAttempt = millis();
            Serial.print(".");
            WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
        }
    } else if (WiFi.status() == WL_CONNECTED && !wifiConectado) {
        wifiConectado = true;
        Serial.println();
        Serial.print("WiFi Conectado con IP: ");
        Serial.println(WiFi.localIP());
        
        // Intentar conectar Firebase
        config.api_key = API_KEY;
        config.database_url = DATABASE_URL;
        Serial.println("Registrando en Firebase...");
        if (Firebase.signUp(&config, &auth, "", "")) {
            Serial.println("Firebase registrado");
            signupOK = true;
        } else {
            Serial.printf("Error en Firebase: %s\n", config.signer.signupError.message.c_str());
        }
        config.token_status_callback = tokenStatusCallback;
        Firebase.begin(&config, &auth);
        Firebase.reconnectWiFi(true);
        
        Firebase.RTDB.setString(&fbdo, "/comandos/comando", "");
        Firebase.RTDB.setBool(&fbdo, "/comandos/enviado", false);
        Firebase.RTDB.setBool(&fbdo, "/comandos/procesado", true);
        Serial.println("Comandos inicializados");
    }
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
    float suma = 0;
    for (int i = 0; i < 200; i++) {
        suma += (float)analogRead(pinACS);
        delay(5);
    }
    offset = (suma / 200.0) * Vref / ADCmax;
    
    // =====================================================
    // INA219
    // =====================================================
    ina219_1_ok = ina219_1.begin();
    ina219_2_ok = ina219_2.begin();
    
    // =====================================================
    // WIFI NO BLOQUEANTE
    // =====================================================
    Serial.println();
    Serial.println("Conectando WiFi...");
    Serial.print("Intentando conectar");
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    lastWiFiAttempt = millis();
    
    Serial.println();
    Serial.println("Sistema listo - Botones disponibles inmediatamente");
    Serial.println("WiFi se conectara en segundo plano si esta disponible");
    Serial.println();
}

// =====================================================
// LOOP
// =====================================================
void loop() {
    // =====================================================
    // CONEXION WIFI NO BLOQUEANTE
    // =====================================================
    conectarWiFiNoBloqueante();
    
    // =====================================================
    // LECTURA DE SENSORES
    // =====================================================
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
    // BOTONES FISICOS (SIEMPRE FUNCIONAN)
    // =====================================================
    if (botonPresionado(pinBotonCarga, lastDebounceTimeCarga)) {
        if (cargando) {
            detenerCarga("Carga pausada");
        } else if (cargaCompletaFlag) {
            cargaCompletaFlag = false;
            digitalWrite(ledVerde, LOW);
            iniciarCargaManual();
        } else if (!descargando) {
            iniciarCargaManual();
        }
        actualizarLEDListo();
    }
    
    if (botonPresionado(pinBotonDescarga, lastDebounceTimeDescarga)) {
        if (descargando) {
            detenerDescarga("Descarga pausada");
        } else if (!cargando) {
            iniciarDescargaManual();
        }
        actualizarLEDListo();
    }
    
    // =====================================================
    // DETECCION DE DESCONEXION
    // =====================================================
    if (cargando && current_mA1 < 3.0 && busVoltage2 < 0.2 && millis() - inicioOperacion > 5000) {
        detenerCarga("ERROR: Supercapacitor desconectado");
        actualizarLEDListo();
        delay(5);
        return;
    }
    
    // =====================================================
    // TIMEOUTS
    // =====================================================
    if (inicioOperacion > 0) {
        if (cargando && (now - inicioOperacion > TIMEOUT_CARGA)) {
            detenerCarga("Timeout carga");
        }
        if (descargando && (now - inicioOperacion > TIMEOUT_DESCARGA)) {
            detenerDescarga("Timeout descarga");
        }
    }
    
    // =====================================================
    // MUESTREO
    // =====================================================
    if (primeraLectura || (now - lastSample >= intervalo)) {
        lastSample = now;
        primeraLectura = false;
        
        if (cargando) {
            // Guardar punto
            Punto p;
            p.t = (millis() - inicioOperacion) / 1000.0;
            p.v_entrada = voltajeEntrada1;
            p.v_banco = busVoltage2;
            p.i = current_mA1 / 1000.0;
            p.p = potenciaEntrada;
            puntosPrueba.push_back(p);
            
            // Actualizar maximos
            if (p.i > corrienteMaxCarga) corrienteMaxCarga = p.i;
            if (p.p > potenciaMaxCarga) potenciaMaxCarga = p.p;
            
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
            
            enviarFirebase(voltajeEntrada1, busVoltage2, current_mA1, potenciaEntrada, "CHARGING");
            
            if (busVoltage2 >= 5.6) {
                detenerCarga("Carga completa");
                digitalWrite(ledVerde, HIGH);
                digitalWrite(ledListo, HIGH);
                cargaCompletaFlag = true;
                enviarFirebase(voltajeEntrada1, busVoltage2, current_mA1, potenciaEntrada, "COMPLETED");
                Serial.println("CARGA COMPLETADA - LED VERDE ENCENDIDO");
            }
        }
        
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
            
            // Guardar punto
            Punto p;
            p.t = (millis() - inicioOperacion) / 1000.0;
            p.v_entrada = 0;
            p.v_banco = busVoltage2;
            p.i = corrienteACS_A;
            p.p = potencia;
            puntosPrueba.push_back(p);
            
            // Actualizar maximos
            if (p.i > corrienteMaxDescarga) corrienteMaxDescarga = p.i;
            if (p.p > potenciaMaxDescarga) potenciaMaxDescarga = p.p;
            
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
            
            enviarFirebase(0, busVoltage2, corrienteACS_mA, potencia, "DISCHARGING");
            
            if (busVoltage2 <= 2.7) {
                detenerDescarga("Descarga completada");
                digitalWrite(ledListo, HIGH);
                enviarFirebase(0, busVoltage2, corrienteACS_mA, potencia, "COMPLETED");
                Serial.println("DESCARGA COMPLETADA");
            }
        }
        actualizarLEDListo();
    }
    
    // =====================================================
    // LEER COMANDOS
    // =====================================================
    if (millis() - lastCommandCheck > COMMAND_CHECK_INTERVAL) {
        lastCommandCheck = millis();
        leerComandos();
    }
    
    // =====================================================
    // HEARTBEAT
    // =====================================================
    static unsigned long lastHeartbeat = 0;
    if (millis() - lastHeartbeat > 5000) {
        lastHeartbeat = millis();
        enviarHeartbeat();
    }
    
    delay(100);
}