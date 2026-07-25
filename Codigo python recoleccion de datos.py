import serial
import time
import pandas as pd
from datetime import datetime
import os
import matplotlib.pyplot as plt
import sys

# =====================================================
# CONFIGURACION SERIAL
# =====================================================
puerto = 'COM3'
baudrate = 115200

try:
    ser = serial.Serial(puerto, baudrate, timeout=0.1)
    time.sleep(2)
    print(f"Conectado al ESP32 en {puerto}")
except serial.SerialException as e:
    print(f"Error al conectar: {e}")
    sys.exit(1)

# =====================================================
# CREAR CARPETA AUTOMATICA
# =====================================================
carpeta = "Datos_Supercapacitor"
os.makedirs(carpeta, exist_ok=True)

# =====================================================
# TIEMPOS
# =====================================================
inicio_carga = time.time()
inicio_descarga = time.time()

cargando = False
descargando = False

# =====================================================
# DATOS CARGA
# =====================================================
t_carga = []
v_entrada = []
i_entrada = []
p_entrada = []
v_supercap_carga = []

# =====================================================
# DATOS DESCARGA (SOLO 3 CAMPOS: tiempo, voltaje, corriente, potencia)
# =====================================================
t_descarga = []
v_supercap_descarga = []
i_descarga = []
p_descarga = []

# =====================================================
# VARIABLES TEMPORALES
# =====================================================
v_in = None
i_in = None
p_in = None
v_cap = None
v_cap_d = None
i_d = None
p_d = None

# =====================================================
# CONTADOR PARA ARCHIVOS UNICOS
# =====================================================
contador_archivos = 0

# =====================================================
# FLAG PARA CONTROLAR EL CIERRE
# =====================================================
programa_ejecutando = True

# =====================================================
# LIMPIAR ARRAYS
# =====================================================
def limpiar_carga():
    t_carga.clear()
    v_entrada.clear()
    i_entrada.clear()
    p_entrada.clear()
    v_supercap_carga.clear()

def limpiar_descarga():
    t_descarga.clear()
    v_supercap_descarga.clear()
    i_descarga.clear()
    p_descarga.clear()

# =====================================================
# EXTRAER NUMERO
# =====================================================
def extraer(linea):
    try:
        if ":" not in linea:
            return None
        
        partes = linea.split(":")
        if len(partes) < 2:
            return None
        
        txt = partes[1].strip()
        
        # Eliminar unidades y caracteres especiales
        txt = txt.replace("V", "")
        txt = txt.replace("mA", "")
        txt = txt.replace("A", "")
        txt = txt.replace("W", "")
        txt = txt.replace("--", "")
        txt = txt.strip()
        
        if txt == "":
            return None
            
        return float(txt)
    except (ValueError, IndexError):
        return None

# =====================================================
# GENERAR NOMBRE UNICO DE ARCHIVO
# =====================================================
def generar_nombre_unico(base_nombre, extension=".csv"):
    global contador_archivos
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    contador_archivos += 1
    return f"{base_nombre}_{timestamp}_{contador_archivos:03d}{extension}"

# =====================================================
# GUARDAR CSV CARGA 
# =====================================================
def guardar_carga():
    if len(t_carga) == 0:
        print("No hay datos de carga para guardar")
        return

    df = pd.DataFrame({
        "Tiempo (s)": t_carga,
        "Voltaje Entrada (V)": v_entrada,
        "Corriente Entrada (mA)": i_entrada,
        "Potencia Entrada (W)": p_entrada,
        "Voltaje Supercap (V)": v_supercap_carga
    })

    df = df.round(2)

    for col in df.columns:
        df[col] = df[col].apply(lambda x: f"{x:.2f}")

    nombre = generar_nombre_unico("Carga")
    ruta = os.path.join(carpeta, nombre)
    
    df.to_csv(ruta, index=False, sep=';', decimal=',')
    print(f"CSV carga guardado: {ruta}")
    print(f"Registros: {len(t_carga)}")
    return ruta

# =====================================================
# GUARDAR CSV DESCARGA
# =====================================================
def guardar_descarga():
    if len(t_descarga) == 0:
        print("No hay datos de descarga para guardar")
        return

    df = pd.DataFrame({
        "Tiempo (s)": t_descarga,
        "Voltaje Supercap (V)": v_supercap_descarga,
        "Corriente (mA)": i_descarga,
        "Potencia (W)": p_descarga
    })

    df = df.round(2)

    for col in df.columns:
        df[col] = df[col].apply(lambda x: f"{x:.2f}")

    nombre = generar_nombre_unico("Descarga")
    ruta = os.path.join(carpeta, nombre)
    
    df.to_csv(ruta, index=False, sep=';', decimal=',')
    print(f"CSV descarga guardado: {ruta}")
    print(f"Registros: {len(t_descarga)}")
    return ruta

# =====================================================
# CERRAR PROGRAMA
# =====================================================
def cerrar_programa():
    global programa_ejecutando
    programa_ejecutando = False
    
    print("\nCerrando programa...")
    
    if cargando and len(t_carga) > 0:
        guardar_carga()
    if descargando and len(t_descarga) > 0:
        guardar_descarga()
    
    if ser.is_open:
        ser.close()
        print("Puerto serial cerrado")
    
    plt.close('all')
    print("Programa finalizado")

# =====================================================
# CONFIGURAR GRAFICAS
# =====================================================
plt.ion()

fig, ((ax1, ax2), (ax3, ax4)) = plt.subplots(2, 2, figsize=(12, 10))

# CARGA - Voltaje
ax1.set_title('CARGA - Voltaje', fontsize=12)
ax1.set_xlabel('Tiempo (s)')
ax1.set_ylabel('Voltaje (V)')
ax1.grid(True, alpha=0.3)

# CARGA - Corriente y Potencia
ax2.set_title('CARGA - Corriente y Potencia', fontsize=12)
ax2.set_xlabel('Tiempo (s)')
ax2.set_ylabel('Corriente (mA) / Potencia (W)')
ax2.grid(True, alpha=0.3)

# DESCARGA - Voltaje
ax3.set_title('DESCARGA - Voltaje', fontsize=12)
ax3.set_xlabel('Tiempo (s)')
ax3.set_ylabel('Voltaje (V)')
ax3.grid(True, alpha=0.3)

# DESCARGA - Corriente y Potencia
ax4.set_title('DESCARGA - Corriente y Potencia', fontsize=12)
ax4.set_xlabel('Tiempo (s)')
ax4.set_ylabel('Corriente (mA) / Potencia (W)')
ax4.grid(True, alpha=0.3)

plt.tight_layout()
plt.show(block=False)

print("Esperando datos...")
print("Presiona Ctrl+C para cerrar")
print("-" * 50)

# =====================================================
# LOOP PRINCIPAL
# =====================================================
try:
    while programa_ejecutando:
        if not plt.fignum_exists(fig.number):
            cerrar_programa()
            break

        if ser.in_waiting:
            linea = ser.readline().decode(errors='ignore').strip()

            if linea == "":
                continue

            print(linea)

            # =====================================================
            # EVENTOS CARGA
            # =====================================================
            if "Iniciando carga" in linea:
                cargando = True
                descargando = False
                inicio_carga = time.time()
                limpiar_carga()
                print(">>> INICIO CARGA")
                v_in = i_in = p_in = v_cap = None

            elif "Carga pausada" in linea:
                cargando = False
                guardar_carga()
                print(">>> CARGA PAUSADA")

            elif "Carga completa" in linea:
                cargando = False
                guardar_carga()
                print(">>> CARGA COMPLETADA")

            # =====================================================
            # EVENTOS DESCARGA
            # =====================================================
            elif "Iniciando descarga" in linea:
                descargando = True
                cargando = False
                inicio_descarga = time.time()
                limpiar_descarga()
                print(">>> INICIO DESCARGA")
                v_cap_d = i_d = p_d = None

            elif "Descarga pausada" in linea:
                descargando = False
                guardar_descarga()
                print(">>> DESCARGA PAUSADA")

            elif "Descarga completada" in linea:
                descargando = False
                guardar_descarga()
                print(">>> DESCARGA COMPLETADA")

            # =====================================================
            # ERROR
            # =====================================================
            elif "ERROR" in linea:
                cargando = False
                descargando = False
                print(">>> ERROR DETECTADO")
                if len(t_carga) > 0:
                    guardar_carga()
                if len(t_descarga) > 0:
                    guardar_descarga()

            # =====================================================
            # CAPTURA CARGA
            # =====================================================
            elif cargando:
                if "Voltaje entrada:" in linea:
                    v_in = extraer(linea)
                elif "Corriente entrada:" in linea:
                    i_in = extraer(linea)
                elif "Potencia entrada:" in linea:
                    p_in = extraer(linea)
                elif "Voltaje banco:" in linea:
                    v_cap = extraer(linea)

                if v_in is not None and i_in is not None and p_in is not None and v_cap is not None:
                    tc = round(time.time() - inicio_carga, 2)
                    t_carga.append(tc)
                    v_entrada.append(v_in)
                    i_entrada.append(i_in)
                    p_entrada.append(p_in)
                    v_supercap_carga.append(v_cap)
                    v_in = i_in = p_in = v_cap = None

            # =====================================================
            # CAPTURA DESCARGA (SOLO 3 VALORES: voltaje, corriente, potencia)
            # =====================================================
            elif descargando:
                if "Voltaje del Supercapacitor:" in linea:
                    v_cap_d = extraer(linea)
                elif "Corriente ACS712:" in linea:
                    i_d = extraer(linea)
                elif "Potencia descarga:" in linea:
                    p_d = extraer(linea)

                if v_cap_d is not None and i_d is not None and p_d is not None:
                    td = round(time.time() - inicio_descarga, 2)
                    t_descarga.append(td)
                    v_supercap_descarga.append(v_cap_d)
                    i_descarga.append(i_d)
                    p_descarga.append(p_d)
                    v_cap_d = i_d = p_d = None

        # =====================================================
        # ACTUALIZAR GRAFICAS
        # =====================================================
        if len(t_carga) > 0 or len(t_descarga) > 0:
            # CARGA - Voltaje
            ax1.clear()
            ax1.set_title('CARGA - Voltaje', fontsize=12)
            ax1.set_xlabel('Tiempo (s)')
            ax1.set_ylabel('Voltaje (V)')
            ax1.grid(True, alpha=0.3)
            if len(t_carga) > 0:
                ax1.plot(t_carga, v_entrada, 'b-', label='Voltaje Entrada', linewidth=2)
                ax1.plot(t_carga, v_supercap_carga, 'r-', label='Voltaje Supercap', linewidth=2)
                ax1.legend()
                ax1.set_ylim(bottom=0)

            # CARGA - Corriente y Potencia
            ax2.clear()
            ax2.set_title('CARGA - Corriente y Potencia', fontsize=12)
            ax2.set_xlabel('Tiempo (s)')
            ax2.set_ylabel('Corriente (mA) / Potencia (W)')
            ax2.grid(True, alpha=0.3)
            if len(t_carga) > 0:
                ax2.plot(t_carga, i_entrada, 'g-', label='Corriente', linewidth=2)
                ax2.plot(t_carga, p_entrada, 'm-', label='Potencia', linewidth=2)
                ax2.legend()
                ax2.set_ylim(bottom=0)

            # DESCARGA - Voltaje
            ax3.clear()
            ax3.set_title('DESCARGA - Voltaje', fontsize=12)
            ax3.set_xlabel('Tiempo (s)')
            ax3.set_ylabel('Voltaje (V)')
            ax3.grid(True, alpha=0.3)
            if len(t_descarga) > 0:
                ax3.plot(t_descarga, v_supercap_descarga, 'r-', label='Voltaje Supercap', linewidth=2)
                ax3.legend()
                ax3.set_ylim(bottom=0)

            # DESCARGA - Corriente y Potencia
            ax4.clear()
            ax4.set_title('DESCARGA - Corriente y Potencia', fontsize=12)
            ax4.set_xlabel('Tiempo (s)')
            ax4.set_ylabel('Corriente (mA) / Potencia (W)')
            ax4.grid(True, alpha=0.3)
            if len(t_descarga) > 0:
                ax4.plot(t_descarga, i_descarga, 'g-', label='Corriente', linewidth=2)
                ax4.plot(t_descarga, p_descarga, 'm-', label='Potencia', linewidth=2)
                ax4.legend()
                ax4.set_ylim(bottom=0)

            plt.tight_layout()
            plt.pause(0.05)

        time.sleep(0.01)

except KeyboardInterrupt:
    print("\nInterrupción del usuario...")
    cerrar_programa()
except Exception as e:
    print(f"\nError inesperado: {e}")
    import traceback
    traceback.print_exc()
    cerrar_programa()