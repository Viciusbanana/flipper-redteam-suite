<div align="center">

<img src="assets/banner.svg" alt="RedTeam Suite for Flipper Zero" width="100%">

<br>

![Firmware](https://img.shields.io/badge/firmware-Momentum%20dev-FF8200?style=for-the-badge)
![Lenguaje](https://img.shields.io/badge/C-puro%20(uFBT%2Ffbt)-00599C?style=for-the-badge&logo=c)
![Apps](https://img.shields.io/badge/apps-26%20.fap-2ea44f?style=for-the-badge)
![UI](https://img.shields.io/badge/UI-espa%C3%B1ol-red?style=for-the-badge)
![Uso](https://img.shields.io/badge/uso-pentest%20AUTORIZADO%20(RoE)-b31b1b?style=for-the-badge)

**Suite de pentesting físico, inalámbrico, HID e IoT para Flipper Zero.**
Apps externas `.fap` en C sobre [Momentum Firmware](https://momentum-fw.dev/) (canal `dev`), con gobierno *Rules of Engagement*, interfaz guiada en español y un único lanzador para las 6 familias.

</div>

---

> [!WARNING]
> **Uso exclusivo en auditorías de seguridad AUTORIZADAS y bajo contrato (Rules of Engagement firmadas).**
> Estas herramientas son para pentest físico profesional en entornos propios o con permiso explícito y por escrito. Operar contra sistemas, tarjetas, mandos o redes de terceros sin autorización es **ilegal**. El autor no se responsabiliza del mal uso. Ver [Aviso legal](#️-aviso-legal-y-ética).

---

## 📑 Índice

- [¿Qué es esto?](#-qué-es-esto)
- [Filosofía de diseño](#-filosofía-de-diseño-ux-cero-fricción)
- [Arquitectura: las 6 familias](#-arquitectura-las-6-familias)
- [Inventario de apps (26)](#-inventario-de-apps-26)
- [El cableado de seguridad: Rules of Engagement](#-el-cableado-de-seguridad-rules-of-engagement)
- [El lanzador único: RedTeam Hub](#-el-lanzador-único-redteam-hub)
- [Compilación e instalación](#️-compilación-e-instalación)
- [Flujo de una auditoría](#-flujo-de-una-auditoría)
- [Límite de alcance (qué NO hace y por qué)](#-límite-de-alcance-qué-no-hace-y-por-qué)
- [Notas honestas / pendientes](#-notas-honestas--pendientes)
- [Aviso legal y ética](#️-aviso-legal-y-ética)

---

## 🐬 ¿Qué es esto?

Una distribución propia de apps para **Flipper Zero** pensada para **auditores de seguridad física** que trabajan bajo contrato en España (y Europa). En lugar de reescribir el firmware, se apoya en **Momentum** (estable, con stack NFC/Sub-GHz/GPIO maduro) y añade **26 apps externas `.fap`** que cubren todo el ciclo de una auditoría:

1. **Armar la sesión** del cliente y aislar sus evidencias.
2. **Detectar e inventariar** credenciales, señales, puertos y dispositivos.
3. **Puntuar el riesgo** y demostrar el impacto (PoC controlada) donde procede.
4. **Registrar y reportar** todo en un informe listo para entregar.

Todo con una regla de oro: **cada acción intrusiva está gobernada por un interruptor maestro de autorización (RoE)** y queda registrada. Si la fase es pasiva o la familia no está habilitada, las apps solo leen y diagnostican.

El porqué de cada decisión está explicado a lo largo de este README; el **cómo compilar** está en **[`GUIA_COMPILACION.md`](GUIA_COMPILACION.md)**.

---

## 🎯 Filosofía de diseño: UX cero fricción

El Flipper se usa **con una sola mano, de pie, a veces delante de un cliente o un jefe**. Por eso toda la suite sigue las mismas reglas:

| Principio | Cómo se aplica |
|---|---|
| **Texto corto y en español** | Nada de jerga ni hexadecimal crudo: *"Acerque la tarjeta…"*, *"Pulse OK para iniciar"*. |
| **Guiado paso a paso** | Cada pantalla dice qué hacer ahora. Nunca una pantalla muerta. |
| **Feedback inmediato** | LED 🟢 OK / 🟡 aviso / 🔴 riesgo, vibración corta y un *Popup* legible de un vistazo. |
| **Navegación coherente** | `Atrás` siempre vuelve sin perder datos ni crashear; `OK` ejecuta la acción principal. |
| **Resumen humano** | Siempre se muestra un estado o un resultado en lenguaje claro, no solo logs. |

---

## 🗂 Arquitectura: las 6 familias

La suite organiza todo en **6 familias** (categorías de Momentum), cada una con su icono *pixel-art* 1-bit 10×10. Desde el **RedTeam Hub** se entra a cualquiera de ellas en un solo sitio.

<table>
  <tr>
    <td align="center" width="16%"><img src="assets/icons/hid_keyboard.png" width="64"><br><b>⌨️ HID / Puesto</b><br><sub>USB · Bluetooth</sub></td>
    <td align="center" width="16%"><img src="assets/icons/nfc_card.png" width="64"><br><b>💳 Acceso físico</b><br><sub>NFC · RFID</sub></td>
    <td align="center" width="16%"><img src="assets/icons/subghz_antenna.png" width="64"><br><b>📡 Radiofrecuencia</b><br><sub>Sub-GHz</sub></td>
    <td align="center" width="16%"><img src="assets/icons/wifi_fan.png" width="64"><br><b>🌐 Inalámbrica</b><br><sub>Wi-Fi · BLE (ESP32)</sub></td>
    <td align="center" width="16%"><img src="assets/icons/gpio_chip.png" width="64"><br><b>🔧 Hardware / IoT</b><br><sub>GPIO · UART</sub></td>
    <td align="center" width="16%"><img src="assets/icons/util_folder.png" width="64"><br><b>📋 Utilidades</b><br><sub>Gestión y reportes</sub></td>
  </tr>
</table>

---

## 📦 Inventario de apps (26)

> **Leyenda de acción:** 👁 solo lectura/escucha · 🟢 PoC propia (gated por RoE) · 🔗 lanza app nativa de Momentum para la parte ofensiva pesada.

### ⌨️ HID / Puesto de trabajo — `USB`
| App | Qué hace | Por qué / para qué | Acción |
|---|---|---|---|
| `ducky_preflight` | Valida un script BadUSB (`.txt` de `/ext/badusb`) **antes** de lanzarlo: comandos, retardos, `STRING`, acciones potentes (powershell, IEX, certutil…). | Evitar sorpresas delante del cliente: sabes qué hará el payload y cuánto tarda antes de conectarlo. No teclea nada. | 👁 |

> La ejecución real del payload se hace con la app nativa **Bad KB** (layout `es-ES`), que lanza el Hub.

### 💳 Acceso físico — `NFC`
| App | Qué hace | Por qué / para qué | Acción |
|---|---|---|---|
| `badge_risk_scorer` | Lee credenciales 125 kHz, identifica la tecnología (EM4100, HID Prox, Indala…) y **puntúa el riesgo** (ALTO sin cifrado → BAJO DESFire AES). | Clasificar de un vistazo lo clonable de una oficina y demostrar el impacto al momento. | 🟢 Emular / Clonar a T5577 · 🔗 MIFARE→NFC nativa |
| `hotel_card_audit` | Llaves de hotel: lee LF y clasifica; para 13.56 MHz hace *handoff* a la app NFC nativa. | Auditar accesos de hostelería, un caso muy común en España. | 👁 · 🔗 |
| `parking_tag_reader` | Lee e identifica tags/llaveros de parking 125 kHz y valora su clonabilidad. | Parkings y barreras corporativas usan mucho EM4100 clonable. | 👁 |
| `nfc_inventory` | Cataloga los `.nfc` de `/ext/nfc` (tipo + UID) en un índice `.md`. | Tener el inventario de tarjetas capturadas listo para el informe. | 👁 |
| `card_diff` | Compara dos capturas (`.nfc`/`.sub`) línea a línea y resalta diferencias. | Ver qué cambia entre dos lecturas (p. ej. antes/después). | 👁 |

### 📡 Radiofrecuencia — `SubGHz`
| App | Qué hace | Por qué / para qué | Acción |
|---|---|---|---|
| `rf_logger` | RSSI en vivo de las bandas ISM europeas (433.92 / 868 MHz). | Saber qué se mueve en el espectro durante un turno. | 👁 RX |
| `rf_baseline_diff` | Captura un "ruido base" y avisa solo cuando aparece **señal nueva**. | Detectar actividad anómala sin mirar la pantalla todo el rato. | 👁 RX |
| `rf_sweep_logger` | Barrido continuo de RSSI por bandas EU → `CSV` en la carpeta del cliente. | Evidencia temporizada del espectro para el informe. | 👁 RX |
| `rf_presence_alarm` | Vigila una frecuencia y avisa (🔴 + vibración) si hay actividad sobre el ruido. | Alarma de presencia/mando en un punto concreto. | 👁 RX |
| `rolling_check` | Analiza un `.sub`: distingue **código fijo (clonable)** vs **rolling code**. | Evaluar el riesgo de un mando sin romper nada. | 👁 |
| `sub_catalog` | Indexa los `.sub` de `/ext/subghz`: frecuencia, protocolo, fijo/rodante. | Catálogo ordenado de capturas Sub-GHz. | 👁 |

> El replay autorizado de código fijo se hace con la app **Sub-GHz nativa** (uno a uno), desde el Hub.

### 🌐 Red inalámbrica — `WiFi` (requiere dev board ESP32)
| App | Qué hace | Por qué / para qué | Acción |
|---|---|---|---|
| `ap_inventory` | Inventario de puntos de acceso vía ESP32 por UART. | Mapa de APs del entorno auditado. | 👁 scan |
| `beacon_audit` | Audita beacons/SSIDs en el aire vía ESP32. | Detectar redes ocultas o nombres sensibles. | 👁 |
| `wifi_reporter` | Vuelca el scan del ESP32 a fichero para el informe. | Evidencia Wi-Fi lista para entregar. | 👁 |

> Captura de handshake, deauth y Evil Portal **no están en la suite**: se lanzan desde la app **Marauder** nativa (ver [límite de alcance](#-límite-de-alcance-qué-no-hace-y-por-qué)).

### 🔧 Hardware / IoT — `Hardware`
| App | Qué hace | Por qué / para qué | Acción |
|---|---|---|---|
| `pin_finder` | Lee el nivel lógico del header GPIO y estima `VCC/GND/TX`/actividad. | Identificar pines de una placa desconocida sin quemarla. | 👁 |
| `baud_hunter` | Autodetecta el *baudrate* de una línea serie escuchando en RX. | Conectarte a una consola sin adivinar la velocidad. | 👁 |
| `printer_port_probe` | Escucha una consola serie (impresoras, red, IoT) y muestra el banner. | Reconocer equipos por su salida serie. | 👁 |
| `voltage_alert` ⚠️ **v0.9** | Lee el voltaje de un pin (ADC) y avisa si es 5 V / 3.3 V. | Evitar dañar el Flipper o la placa al conectar. | 👁 *(calibración a validar en banco)* |

### 📋 Utilidades y reportes — `Utilidades`
| App | Qué hace | Por qué / para qué | Acción |
|---|---|---|---|
| `engagement_mode` | **Arma la auditoría**: crea/selecciona la carpeta del cliente (`/ext/audits/AAAA-MM-DD_Cliente/`) y publica el estado en `roe.conf` (arranca en fase PASIVA). | Aislar todas las evidencias por expediente desde el minuto uno. | — |
| `roe_guard` | **Guardián maestro**: fase PASIVA↔ACTIVA, habilitación de PoC **por familia** con confirmación, y parada segura. | El interruptor que decide si las apps pueden ejecutar acciones intrusivas. | gobierna al resto |
| `scope_guard` | Panel **solo lectura** del alcance RoE vigente. | Ver de un vistazo qué tienes habilitado antes de actuar. | 👁 |
| `field_notes` | Notas de campo con sello de hora → `field_notes.txt` del cliente. | Registrar hallazgos (`[PUERTA ABIERTA]`, `[PC SIN BLOQUEAR]`…) al instante. | — |
| `report_export` | Consolida `engagement.log` + notas en `report_<fecha>.md`. | Salir de la auditoría con el informe casi hecho. | 👁 |
| `engagement_timeline` | Reúne `engagement.log` + `field_notes.txt` en un `timeline_<fecha>.md`. | Reconstruir la cronología de la auditoría. | 👁 |

### 🚀 Lanzador — `Tools`
| App | Qué hace |
|---|---|
| `red_team_hub` | **Menú único en español** con las 6 familias; lanza tanto las apps propias como las nativas de Momentum. El punto de entrada de toda la suite. |

---

## 🔒 El cableado de seguridad: Rules of Engagement

El corazón de la suite es un **contrato de autorización compartido** (`roe_shared.h/.c`) que se copia en cada app capaz de ejecutar una acción intrusiva. El estado se guarda en `/ext/apps_data/redteam_suite/roe.conf`.

```text
           ┌──────────────────┐
           │  Engagement_Mode │  arma la sesión, crea /ext/audits/<cliente>/
           └────────┬─────────┘  y escribe roe.conf (fase PASIVA por defecto)
                    │
                    ▼
           ┌──────────────────┐   fase PASIVA ↔ ACTIVA
           │    RoE_Guard     │   habilita PoC por familia (con confirmación)
           └────────┬─────────┘   + parada segura (apaga todo)
                    │
   antes de CUALQUIER PoC:  roe_action_allowed(&state, Familia)
                    │                       │
              true  ▼                 false ▼
        ┌────────────────────┐   ┌────────────────────┐
        │ ejecuta la PoC +   │   │ solo detección /   │
        │ LED/vibro + log    │   │ lectura (sin PoC)  │
        └────────────────────┘   └────────────────────┘
```

Una acción intrusiva solo se ejecuta si: **sesión armada `&&` fase ACTIVA `&&` familia habilitada**. En cualquier otro caso la app se limita a leer y diagnosticar. Familias: `Nfc`, `Hid`, `Subghz`, `Wifi`, `Hardware`. **La "parada segura" de RoE_Guard vuelve todo a pasivo de golpe.**

---

## 🚀 El lanzador único: RedTeam Hub

Para no perderte entre los menús por defecto de Momentum (`Apps → Tools / Misc / NFC…`), el **RedTeam Hub** te da **un solo punto de entrada**: abre directamente las 6 familias y, dentro de cada una, lanza:

- **Tus apps propias** `.fap` (resueltas por `appid` buscando en varios directorios → resistente a dónde las instales).
- **Las apps nativas/bundled de Momentum** por nombre (`Bad KB`, `NFC`, `Sub-GHz`, `125 kHz RFID`, `GPIO`, `Infrared`…) y por appid (`mfkey`, `nfc_magic`, `picopass`, `subghz_bruteforcer`, `esp32_wifi_marauder`…).

Como el Flipper corre **una app con GUI a la vez**, el Hub hace *handoff* (`loader_enqueue_launch` + `view_dispatcher_stop`) y vuelve a tu menú al cerrar la app hija. Si una app nativa no está instalada, muestra un aviso limpio (*"Falta app…"*), nunca una pantalla muerta.

> **Consejo:** ancla `RedTeam Hub` en **Favoritos** (mantén OK sobre la app) o ponlo como **Main Menu** de Momentum para tener la suite entera a un clic.

---

## 🛠️ Compilación e instalación

Toda la suite se compila con **uFBT** en tu PC (no se compila en este repo). El paso a paso completo — inventario, qué sustituir, estructura en la microSD y APIs verificadas — está en:

### 👉 **[`GUIA_COMPILACION.md`](GUIA_COMPILACION.md)**

Resumen rápido, para **cada carpeta de app**:

```bat
cd <carpeta_app>
ufbt            :: compila (genera el .fap)
ufbt launch     :: compila, sube e inicia en el Flipper conectado
```

uFBT compila **todos los `.c` de la carpeta** (incluida la copia de `roe_shared.c`). Cada carpeta es **autocontenida**: no muevas archivos entre ellas.

**Requisitos:** Windows/Linux/macOS con `uFBT`, SDK de **Momentum canal `dev`**, y un Flipper Zero con ese firmware. Las apps Wi-Fi/BLE requieren además una **dev board ESP32** con Marauder flasheado.

---

## 🧭 Flujo de una auditoría

1. **`Engagement_Mode`** → *Iniciar engagement → Armar* (crea la carpeta del cliente y `roe.conf`, fase PASIVA).
2. **`RoE_Guard`** → *Fase: ACTIVA* + habilita la familia que vas a usar (confirmación RoE).
3. Trabaja desde el **`RedTeam Hub`**: detección/lectura, y PoC donde aplique (gated por RoE).
4. **`Field_Notes`** para anotar hallazgos; **`Scope_Guard`** para ver qué tienes habilitado.
5. **`Report_Export`** / **`Engagement_Timeline`** → informe y cronología `.md` del cliente.
6. Al acabar, **`RoE_Guard` → Fase: PASIVA** (parada segura: apaga todas las PoC).

---

## 🚧 Límite de alcance (qué NO hace y por qué)

Esta suite es deliberadamente **defensiva y de diagnóstico**. Hay capacidades ofensivas "duras" que **no se reimplementan aquí**; para ellas el Hub **lanza las apps nativas que ya trae tu Momentum**, mantenidas por su propio proyecto:

| Capacidad ofensiva | Dónde vive (se lanza, no se reimplementa) |
|---|---|
| Payloads BadUSB (layout es-ES) | `Bad KB` nativa |
| Recuperación de claves MIFARE / MFKey32 | `mfkey`, app `NFC` nativa |
| Fuerza bruta / brute-force Sub-GHz | `subghz_bruteforcer` nativa |
| Wi-Fi deauth / handshake / Evil Portal | `esp32_wifi_marauder` nativa |

**No se construye, aunque se pida "bajo responsabilidad propia o del jefe":** herramientas cuyo fin es **romper cifrado** (rolling code / KeeLoq), **fuerza bruta** de accesos (generadores de mandos, brute-force de barreras), **deauth/DoS**, **captura de credenciales** (Evil Portal) o **payloads de evasión/stealth**. Un interruptor o un descargo de responsabilidad **no cambian lo que la herramienta hace**. Alternativas legítimas: detección de rodante → `rolling_check`; replay autorizado de código fijo → app Sub-GHz **nativa**, uno a uno.

---

## 📝 Notas honestas / pendientes

- **No compilado en este repo.** Todo el código está verificado contra las cabeceras de Momentum `dev` y `targets/f7/api_symbols.csv`, pero la compilación final la haces tú con `ufbt`. Si algo se queja, pega la salida y se corrige.
- **`voltage_alert` es v0.9**: el mapa pin→canal ADC y la calibración **hay que validarlos en banco** con una referencia conocida antes de fiarte del aviso de voltaje.
- **Wi-Fi/BLE** necesita una **dev board ESP32** (p. ej. Marauder) ya flasheada y conectada al UART (pines 13/14).
- Se respetan los *flags* `-Werror` de Momentum (unused-function, format-truncation, address): barrido hecho en las 26 apps.

---

## ⚖️ Aviso legal y ética

Este proyecto se publica **para uso profesional en auditorías de seguridad autorizadas**. Al usarlo, aceptas que:

- Solo operarás sobre sistemas, tarjetas, señales, redes o dispositivos **de tu propiedad** o para los que tengas **autorización explícita y por escrito** (Rules of Engagement / contrato).
- Cumplirás la legislación aplicable (en España, entre otras, el Código Penal en materia de acceso ilícito a sistemas y descubrimiento de secretos, y el RGPD/LOPDGDD respecto a datos personales).
- El acceso no autorizado a sistemas o datos ajenos es un **delito**. El autor y colaboradores **no se responsabilizan** del uso indebido de estas herramientas.

El enfoque de la suite (detección, scoring, inventario y gobierno RoE, con la ofensiva pesada delegada a apps nativas) busca precisamente que el operador **demuestre impacto de forma controlada y trazable**, no que cause daño.

---

<div align="center">
<sub>Hecho para <b>Flipper Zero</b> sobre <a href="https://momentum-fw.dev/">Momentum Firmware</a> · UI en español · pentest físico autorizado 🇪🇸</sub>
</div>
