# Suite pentest Flipper Zero — Guía de compilación e instalación

Firmware objetivo: **Momentum canal `dev`** (mntm-012). Herramienta: **uFBT** en Windows 11.
Todas las APIs y símbolos verificados contra el código fuente de `dev` y `targets/f7/api_symbols.csv`.
**No se ha compilado en el entorno de Claude** (sin SDK): si `ufbt` da un aviso, pégalo y se corrige.

> Alcance: la suite es para **pentest físico autorizado bajo Rules of Engagement**. Las apps propias hacen
> detección, lectura/scoring, clonado/emulación LF, gobierno RoE, inventario/baseline (solo escucha) y
> reporte. La **explotación ofensiva pesada** (BadUSB payloads, dump/MFKey32 MIFARE, replay/fuzzing Sub-GHz,
> deauth/handshake/Evil Portal del ESP32) **no está reimplementada**: el RedTeam_Hub lanza para eso las
> **apps nativas** que ya trae tu firmware.

---

## 1. Inventario de apps (26) por familia

| Familia / categoría | App (appid) | Qué hace | PoC/acción |
|---|---|---|---|
| **Utilidades** | `engagement_mode` | Arma la auditoría, aísla logs en `/ext/audits/<fecha>_<cliente>`, publica estado en `roe.conf` | — |
| Utilidades | `roe_guard` | Guardián: fase PASIVA/ACTIVA y habilitación de PoC por familia + parada segura | gobierna al resto |
| Utilidades | `scope_guard` | Panel solo lectura del alcance RoE vigente | — |
| Utilidades | `field_notes` | Notas de campo con sello de hora → `field_notes.txt` | — |
| Utilidades | `report_export` | Consolida `engagement.log` + notas en `report_<fecha>.md` | — |
| Utilidades | `engagement_timeline` | Reúne `engagement.log` + `field_notes.txt` del cliente en un `timeline_<fecha>.md` | solo lectura |
| **Puesto/HID** (`USB`) | `ducky_preflight` | Valida un script BadUSB (`.txt` de `/ext/badusb`) antes de usarlo: comandos, retardos, acciones potentes | solo lectura, no teclea |
| **Acceso NFC/RFID** (`NFC`) | `badge_risk_scorer` | Lee 125 kHz, puntúa riesgo | **Emular/Clonar UID** (gated RoE); MIFARE→nativa |
| NFC | `hotel_card_audit` | Llaves de hotel: LF + handoff a NFC nativa (MIFARE) | lectura/análisis |
| NFC | `parking_tag_reader` | Tags de parking 125 kHz: lee y valora clonado | lectura |
| NFC | `nfc_inventory` | Cataloga los `.nfc` de `/ext/nfc` (tipo + UID) en un índice `.md` | solo lectura |
| NFC | `card_diff` | Compara dos capturas (`.nfc`/`.sub`) línea a línea y resalta diferencias | solo lectura |
| **Sub-GHz** (`SubGHz`) | `rf_logger` | RSSI en vivo de bandas ISM EU (433/868) | solo RX |
| SubGHz | `rf_baseline_diff` | Baseline de RSSI + diff en vivo (actividad nueva) | solo RX |
| SubGHz | `rolling_check` | Analiza un `.sub`: código rodante vs fijo | lectura fichero |
| SubGHz | `rf_sweep_logger` | Barrido continuo de RSSI en bandas EU → CSV en la carpeta del cliente | solo RX |
| SubGHz | `rf_presence_alarm` | Vigila una frecuencia y avisa (LED rojo+vibro) ante actividad sobre el ruido | solo RX |
| SubGHz | `sub_catalog` | Indexa los `.sub` de `/ext/subghz`: frecuencia, protocolo, fijo/rodante | solo lectura |
| **Wi-Fi/BLE** (`WiFi`) | `ap_inventory` | Inventario de APs vía ESP32 (UART) | scan/escucha |
| WiFi | `beacon_audit` | Beacons/SSIDs vía ESP32 (UART) | escucha |
| WiFi | `wifi_reporter` | Vuelca el scan del ESP32 a fichero para el informe | escucha |
| **Hardware** (`Hardware`) | `pin_finder` | Estima VCC/GND/TX por nivel lógico del header GPIO | solo lectura |
| Hardware | `baud_hunter` | Autodetecta baudrate de una línea serie | solo escucha |
| Hardware | `printer_port_probe` | Muestra el banner de una consola serie (impresoras/red/IoT) | solo escucha |
| Hardware | `voltage_alert` | **v0.9** — lee voltaje de un pin (ADC) y avisa | ⚠ canal/calibración a confirmar en banco |
| **Lanzador** (`Tools`) | `red_team_hub` | Menú único en español: 6 familias → apps propias + nativas | lanza |

### 1b. Apps nativas / bundled que ahora lanza el Hub

Estas **no las compilas tú**: vienen con Momentum (built-in del firmware o incluidas en el submódulo
`Next-Flip/Momentum-Apps`). El Hub las abre; si alguna no estuviera instalada verás un aviso limpio
("Falta app …"), nunca una pantalla muerta. Nombres y appids verificados contra `dev`.

| Familia | Built-in del firmware (por nombre) | Bundled Momentum (por appid) |
|---|---|---|
| Puesto / HID | `Bad KB`, `U2F` | — |
| Acceso NFC/RFID | `NFC`, `125 kHz RFID`, `iButton` | `mfkey` (MFKey), `nfc_magic`, `picopass` (HID iClass), `seader`, `nfc_maker` |
| Sub-GHz | `Sub-GHz` | `subghz_bruteforcer`, `subghz_playlist` |
| Wi-Fi / BLE | — | `esp32_wifi_marauder`, `wifi_scanner`, `esp_flasher` |
| Hardware / IoT | `GPIO`, `Infrared` | `i2ctools`, `gpio_sentry_safe` (Sentry Safe) |

> La capacidad ofensiva "dura" (brute force de código fijo con `subghz_bruteforcer`, recuperación de
> claves MIFARE con `mfkey`, Wi-Fi con Marauder, etc.) **ya vive en esas apps de Momentum**, mantenidas por
> su proyecto. El Hub solo las enlaza; yo no reimplemento ni empaqueto cripto-cracking ni fuerza bruta propios.

---

## 2. Compilar e instalar cada app

Para **cada** carpeta de app:

```bat
cd C:\Users\Jose\<carpeta_app>
ufbt            :: compila (genera el .fap)
ufbt launch     :: compila, sube e inicia en el Flipper conectado
```

uFBT compila automáticamente **todos los `.c` de la carpeta** (incluido `roe_shared.c` donde está presente).
Cada carpeta es **autocontenida**: no muevas archivos entre carpetas.

Apps que incluyen su copia de `roe_shared.h/.c` (gobierno/logging): `engagement_mode`, `roe_guard`,
`badge_risk_scorer`, `scope_guard`, `field_notes`, `report_export`, `parking_tag_reader`,
`hotel_card_audit`, `wifi_reporter`.

---

## 3. Qué hay que SUSTITUIR respecto a lo que ya tenías

Si ya tenías versiones anteriores en tu PC, **sustituye estas** (cambiaron en este cierre):

- `engagement_mode/application.fam` → categoría ahora `Utilidades` + `fap_icon` activado. (Añade `engagement_mode.png`.)
- `roe_guard/application.fam` → categoría `Utilidades` + `fap_icon`. (Añade `roe_guard.png`.)
- `badge_risk_scorer/application.fam` → `fap_icon` activado. (Añade `badge_risk_scorer.png`.)
- `red_team_hub/red_team_hub.c` → ahora enlaza TODAS las apps nuevas + busca en más directorios. (Añade `red_team_hub.png` y `fap_icon` en su `.fam`.)

Todo lo demás son **carpetas nuevas** (crear): `scope_guard`, `report_export`, `field_notes`, `pin_finder`,
`baud_hunter`, `printer_port_probe`, `voltage_alert`, `rf_logger`, `rf_baseline_diff`, `rolling_check`,
`parking_tag_reader`, `hotel_card_audit`, `ap_inventory`, `beacon_audit`, `wifi_reporter`.

---

## 4. Iconos

7 PNG 10×10 1-bit en `/icons/`: `hid_keyboard`, `nfc_card`, `subghz_antenna`, `wifi_fan`, `gpio_chip`,
`util_folder`, `hub_grid`. Ya copiados dentro de cada carpeta como `<appid>.png` y referenciados con
`fap_icon`. Si quieres un icono distinto por app, sustituye el PNG (mantén 10×10, 1 bit, blanco/negro).

---

## 5. Estructura resultante en la microSD

Tras `ufbt launch`, cada `.fap` queda en `/ext/apps/<categoría>/<appid>.fap`:

```
/ext/apps/
  Utilidades/   engagement_mode, roe_guard, scope_guard, field_notes, report_export
  NFC/          badge_risk_scorer, hotel_card_audit, parking_tag_reader
  SubGHz/       rf_logger, rf_baseline_diff, rolling_check
  WiFi/         ap_inventory, beacon_audit, wifi_reporter
  Hardware/     pin_finder, baud_hunter, printer_port_probe, voltage_alert
  Tools/        red_team_hub
/ext/audits/                     (logs por cliente, los crea Engagement_Mode)
/ext/apps_data/redteam_suite/    (roe.conf = estado del guardián)
```

El **RedTeam_Hub** encuentra tus `.fap` buscando en varios directorios, así que aunque cambies la
categoría seguirá localizándolas. Ánclalo en **Favoritos** (mantén OK sobre la app) o ponlo como **Main
Menu** de Momentum para tener un único punto de entrada.

---

## 6. Flujo de trabajo de una auditoría

1. **Engagement_Mode** → *Iniciar engagement → Armar* (crea carpeta del cliente y `roe.conf`, fase PASIVA).
2. **RoE_Guard** → *Fase: ACTIVA* + habilita la familia que vayas a usar (confirmación RoE).
3. Trabaja desde **RedTeam_Hub**: detección/lectura, y PoC donde aplique (gated por RoE_Guard).
4. **Field_Notes** para anotar; **Scope_Guard** para ver qué tienes habilitado.
5. **Report_Export** → informe `.md` del cliente.
6. Al acabar, vuelve a **Fase: PASIVA** en RoE_Guard (parada segura: apaga todas las PoC).

---

## 7. Notas honestas / pendientes

- **No compilado aquí.** Verificado contra `dev` + `api_symbols.csv`. Pega cualquier aviso de `ufbt`.
- **voltage_alert v0.9**: el mapa pin→canal ADC (PC0 = canal 1) y la calibración **hay que validarlos en
  banco** con una referencia conocida. El ADC mide máx. ~3.3 V directos (para 5 V, divisor externo). No lo
  uses como protección real hasta validarlo.
- **Wi-Fi/BLE**: requieren una **dev board ESP32** con firmware compatible (p. ej. Marauder) ya flasheado,
  conectada al UART (pines 13/14). Las apps solo piden listados/escaneos y muestran/guardan la salida.
- **Ofensiva pesada**: por diseño se delega en las apps nativas que lanza el Hub (Bad KB, NFC, Sub-GHz).
- **Lote nuevo (7 apps, 31-dic)**: `rf_sweep_logger`, `rf_presence_alarm`, `sub_catalog`, `nfc_inventory`,
  `card_diff`, `engagement_timeline`, `ducky_preflight`. Todas de lectura/registro/organización; reusan
  APIs ya verificadas (subghz_devices, storage, módulos GUI). `ducky_preflight` **no teclea**: solo revisa
  el script antes de que lo lances. Igual que el resto: **sin compilar aquí**, pega los avisos de `ufbt`.
- **Fuera de alcance (no se construye), aunque sea "bajo responsabilidad propia o del jefe"**: herramientas
  cuyo fin es **romper cifrado** (código rodante / KeeLoq) o **fuerza bruta** de accesos (generadores de
  mandos, brute-force de barreras). Un interruptor o un descargo no cambian lo que la herramienta hace.
  Detección de rodante → `rolling_check`; replay autorizado de código fijo → app Sub-GHz **nativa** (uno a uno).
