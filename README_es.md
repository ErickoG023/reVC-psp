# reVC-psp (Build `opt-render`) — Port Nativo de GTA: Vice City para PSP

> **Avisos Importantes**
> - **NO incluye archivos de Rockstar Games.** Ni el instalador de Windows (`.exe`) ni la carpeta `manual/` contienen datos de *Grand Theft Auto: Vice City* (`.img`, `.txd`, `.dff`, `main.scm`, audio, `.gxt` ni mapas). Necesitas tu propia copia legítima de PC de *GTA: Vice City* (v1.0).
> - **PSP-1000 NO está soportada ni probada.** Esta compilación apunta a **PSP-2000, PSP-3000, PSP Go y PSP Street (E1000)** (64 MB de RAM). **No** está diseñada ni probada en PSP-1000 — principalmente porque no cuento con una PSP-1000 para probarla, y sus 32 MB de RAM frente a los 64 MB de los modelos posteriores hacen muy probable que falle por falta de memoria.
> - **El menú QoL está en BETA.** El menú de Calidad de Vida (`MENUPAGE_QOL_SETTINGS`: auto-apuntado, sensibilidad de mira, cámara en 3ª persona al apuntar, moverse al disparar armas pesadas, ajustes de cámara, agarre en moto, auto-volteo, auto-sprint, zoom de radar, mantener radio y armas) está marcado como **BETA** y aún requiere más pruebas en hardware real.
> - **Últimos bloques pendientes de pruebas largas en consola.** El Selector de Misiones, las luces LOD 2DFX, el bloque de iluminación nocturna, el menú QoL y el arreglo de recorte del agua compilan limpiamente y van incluidos en este `EBOOT.PBP`, pero todavía no tienen sesiones largas medidas con `psp_perf.log` en PSP-2000 real.

---

## Instalación

### Opción 1: Instalador rápido de Windows (`reVC-PSP-OptRender-Installer.exe`)
1. Ejecuta `reVC-PSP-OptRender-Installer.exe` en Windows (binario estático autocontenido; embebe `EBOOT.PBP`, `README_en.md` y `README_es.md`, con **cero** archivos de Rockstar).
2. Selecciona tu propia carpeta de *GTA: Vice City 1.0* para PC (debe contener `models\gta3.img`, `models\gta3.dir`, `AUDIO\`, `data\` y `TEXT\`).
3. Elige una carpeta de salida (por ejemplo `E:\PSP\GAME` en tu Memory Stick o cualquier carpeta del PC).
4. Pulsa **Convert & Install to reVC\**. Espera 1–2 minutos mientras `pspconv` convierte las texturas y `models\gta3.img` desde tu copia de PC.
5. Si exportaste a una carpeta del PC, copia toda la carpeta `reVC\` a `ms0:/PSP/GAME/reVC/` en tu PSP.

### Opción 2: Instalación manual (carpeta `manual/`)
1. Copia las carpetas de tu *GTA: Vice City 1.0* de PC (`anim\`, `Audio\`, `data\`, `models\`, `TEXT\`) a `ms0:/PSP/GAME/reVC/`. (El audio es opcional: solo `SFX.RAW`/`SFX.SDT` para efectos, o todo `Audio\` para radio y voces.)
2. Ejecuta `manual\pspconv.exe` en Windows para convertir las texturas y `gta3.img` desde tu carpeta de PC:
   ```cmd
   pspconv.exe "C:\ruta\a\GTA Vice City" "C:\VC-PSP-out"
   ```
   Copia las carpetas `models\` y `txd\` generadas en `C:\VC-PSP-out\` dentro de `ms0:/PSP/GAME/reVC/`, sobrescribiendo las de PC.
3. Copia `manual\EBOOT.PBP` a `ms0:/PSP/GAME/reVC/EBOOT.PBP`.
4. Opcional: copia `manual\reVC.ini.example` como `reVC.ini` (de todos modos el juego genera `reVC.ini` y `psp_settings.txt` automáticamente al arrancar).
5. Nota: si necesitas los extras de interfaz/fuentes (`gamefiles/`) del repositorio original `PSPNATIVEPORTS/reVC-psp`, tómalos directamente de allí. Este paquete los omite intencionalmente para no incluir archivos `.gxt`/`.txd`/`.scm`.

### Controles y atajos
- Esquema estilo VCS para PSP (cruceta/stick analógico, Equis acelerar/correr, Cuadrado frenar/saltar, Círculo disparar, Triángulo subir/bajar, R apuntar/freno de mano, L centrar cámara, Select modo de cámara, Start pausa).
- **`L + R + SELECT`**: activa/desactiva el contador compacto de FPS en pantalla (también en Configuración de Gráficos).
- **`L + R + START`**: abre/cierra el overlay en vivo de Trucos/Dev y Selector de Misiones (`PLAYER`, `VEHICLE`, `WORLD`, `WARP`, `MISSIONS`).

---

## Solución de problemas (¿Qué hacer si algo sale mal?)

- **Faltan archivos / crash al iniciar / error de texturas sin convertir:** Verifica que `models\gta3.img`, `models\gta3.dir`, `models\*.txd` y `txd\*.txd` en `ms0:/PSP/GAME/reVC/` sean los archivos *convertidos* por `pspconv.exe` y no los originales de PC. Comprueba también que existan `anim\`, `data\` y `TEXT\`.
- **Pantalla negra, congelamiento o salida repentina al XMB:** Revisa `ms0:/psp_crash.log` en la **raíz** de la Memory Stick (escrito por `revccrash.prx` y el watchdog de 3 s). Desactiva plugins extra del CFW (cwcheat, capturadores, reproductores) si falta RAM.
- **Ajustes raros o glitches de menú tras actualizar:** Borra `reVC.ini` (y/o `psp_settings.txt`) dentro de `ms0:/PSP/GAME/reVC/` y vuelve a abrir el juego para regenerar los valores por defecto.
- **Bajos FPS en tiroteos intensos, lluvia o tráfico denso:** En **Opciones → Gráficos**, cambia `FOG PRESET` a `MEDIUM` o `LOW`, deja `CAR REFLECT` en `OFF`, prueba desactivar `ENHANCED LIGHTS` o `2DFX LIGHTS`, o usa `FPS LIMIT` en `20 FPS` para un ritmo más estable.
- **Aviso de partidas guardadas y Selector de Misiones:** **No sobrescribas tu partida principal después de usar el Selector de Misiones.** La compilación bloquea el guardado durante la sesión tras lanzar una misión desde el selector (para proteger la progresión y barreras de puentes), pero conviene respaldar `PSP/SAVEDATA/REVC00001SLOT*` antes de probar.

---

Con total honestidad: esto fue puro **vibecoding** nacido de la obsesión por exprimir todo lo posible una PSP-2000. No es una remasterización comercial ni promete 30 FPS clavados en todo el juego — simplemente es una rama personal más fluida, más vistosa y más configurable construida sobre el port `reVC-psp` V5.5 de `PSPNATIVEPORTS`.

Qué incluye respecto a V5.5 base:
- **Presets de distancia de dibujado y niebla (`LOW`, `MEDIUM`, `HIGH`, `DYNAMIC`, `PS2`, `PC`)**, más opciones en vivo para **reflejos de coches**, **filtro de color PS2/VCS** y **estelas/motion blur**.
- **Luces lejanas nocturnas (`2DFX LIGHTS`)**: las farolas, balizas y semáforos de toda la bahía aparecen en el horizonte por la noche en lugar de salir de golpe frente al jugador.
- **Iluminación nocturna, bloom y sombras (`ENHANCED LIGHTS`)**: contraste nocturno más marcado (menos gris lavado), bloom más suave en neones, faros/frenos más visibles y sombras de suelo un poco más lejanas.
- **Overlay en vivo (`L + R + START`)**: menú legible de Trucos/Dev con un **Selector de Misiones** (35 misiones, incluidas pesadas como *The Job*) para probar rendimiento o divertirse.
- **Corrección de recorte del agua**: diseñada para eliminar los cuadros recortados hacia el cielo y la banda azul en hardware real PSP-2000 al mirar el agua en diagonal o desde puentes.
- **Menú QoL (BETA)**: toggles opcionales en **Opciones → QoL** (todos en `OFF` por defecto): auto-apuntado mejorado, sensibilidad de mira, apuntado en 3ª persona con rifles/armas pesadas (el francotirador sigue en 1ª persona), caminar disparando armas pesadas, cámara de coche más alta, sin sacudida de cámara, agarre en moto, auto-volteo, auto-sprint, radar más amplio, recordar radio y conservar armas al morir/ser arrestado.

**Rangos aproximados de FPS observados en una PSP-2000 real (333/166 MHz):**
Datos extraídos de logs `psp_perf*.log` durante pruebas reales (principalmente preset `MEDIUM`, *sin* prometer 30 FPS fijos, y previos a los últimos bloques 2DFX/Night Lights/QoL/agua):
- **Quieto / paseo tranquilo:** aprox. **28–30 FPS**.
- **Conducción normal / escape con lluvia:** aprox. **27–30 FPS** en tramos ligeros (con caídas puntuales por streaming o lluvia + reflejos).
- **Misiones y persecución 3★ (*Sir, Yes Sir!*):** aprox. **27–29 FPS** de media en la compilación mejorada (`psp_perf4.log`), frente a **22–25 FPS** en pruebas anteriores.
- **Tiroteos pesados (muchos soldados en pantalla):** aprox. **17–20 FPS** en el último log en disco (`psp_perf4.log`, subiendo desde **12–15 FPS** en capturas previas).
- **Nota:** Activar `CAR REFLECT` o usar los presets `PS2`/`PC` con lluvia densa o combates consume más tiempo de cuadro.

---

Desglose técnico

*Advertencia: a partir de aquí empieza la fábrica de espagueti de C++ nocturno, suposiciones sobre la caché L1 de 16 KB y perfilado MIPS pegado con cinta que por algún milagro arranca en hardware real.*

### 1. Restricciones de hardware y configuración de compilación
- **Hardware:** Sony PSP-2000/3000/Go/Street — CPU MIPS Allegrex a 333 MHz (`clk:333/166`), FPU hardware solo en precisión simple (`float`), 64 MB de RAM (`~41,216 KB` `heapTotal` medidos tras reducir `LIST_SIZE`), **2 MB eDRAM**, GE de función fija (sin shaders programables), Z-buffer de 16 bits, `480×272` RGB565 (`BUF_WIDTH = 512`).
- **Compilador / Enlazador (`src/CMakeLists.txt`, `vendor/librw/src/CMakeLists.txt`):** Release (`-O3 -DNDEBUG`), `-G0 -ffast-math -fsingle-precision-constant -fno-exceptions -fno-rtti -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-strict-aliasing`, con `--wrap` para `malloc`/`calloc`/`realloc`/`memalign`/`free`/`sinf`/`cosf`/`sceKernelCreateThread`/`sceGeListUpdateStallAddr`/`abort`/`exit`/`__cxa_throw`.
- **Tamaño del binario (`build-psp/src/reVC`):** `.text` `4,794,300 B`, `.rodata` `335,652 B`, `.data` `89,900 B`, `.bss` `3,834,680 B` (`EBOOT.PBP` `7,170,838 B`).
- **Uso de eDRAM (~1,428 KB / 2,048 KB):** `3 × 272 KB` buffers de color (`fbRel[0..2]`), `1 × 272 KB` profundidad 16-bit, `BLUR_REL` (`4 * FB_SIZE`, `272 KB`), `BLOOM_REL` (`5 * FB_SIZE`, `240×136` stride `256`, `~68 KB`).
- **Búferes estáticos GE y audio:** `LIST_SIZE = 640 KB` (antes `1,536 KB`; pico observado `208 KB`), `BAKE_POOL_BYTES = 640 KB` (antes `448 KB`), `OVERLAY_MAX_WORDS = 16,384` (`64 KB`, `halfRateHud = 1`), `IM2D_BATCH_MAX = 512`, `sfxArena = 3,072 KB` contigua `memalign(64, ...)`, `MIX_SAMPLES = 768` @ `16 kHz` (antes `384`).
- **Presupuesto de streaming:** `PSP_STREAMING_MEMORY = 24 MB` menos `(sfxCacheKB + 1536 KB)`, con techo duro en **`18 MB` (`18,432 KB`)** dentro de `pspStreamingBudget()`. `CdStream_posix.cpp` mantiene el I/O original salvo `pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL)` en `CdStreamThread` (y `__sync_synchronize()` en `CdStreamShutdown()`). `FileMgr.cpp`, `FileMgr.h` y `vendor/librw/src/base.cpp` son idénticos a `0df9811`.

### 2. Pipeline `opt-render`, Lote 3A/3B y estabilidad real
- **Deadlock GE y expulsión segura (`pspdevice.cpp`, `psp.cpp`):** `geFlushFreesNow()`, `geDeferFree()` y `grabFrameBuffer()` omiten `geSync()` cuando `frameOpen == true`; `memFailed()` limita descargas a mitad de cuadro (`2` modelos, corta si `geFreeCount >= GEFREE_MAX - 256`). `evictRaster()` llama a `overlayDiscard()` e incrementa `bakeEpoch++`.
- **Carrera de expulsión en audio (`sampman_psp.cpp`):** `lockMix()` protege la búsqueda de puntero / escritura en `pendingCh[]` y `sampleInUse()`. `sfxArena` aísla las muestras SFX del heap global.
- **Lote 3A:** Fix del busy-poll a 10 kHz en `sem_wait()` (`pthread-embedded`): `tC` (`CdStreamThread`) bajó de `7.49 ms` a `0.27 ms` de media; `LIST_SIZE` `1,536 → 640 KB`; `CTimer::Update()` en aritmética entera/float (`frameTimeLogicalX3`); caché `s_lastRadarX/Y` en `Radar.cpp`; `doSpec` condicionado a `envMapEnabled` para mantener vehículos en `bakeReplay`.
- **Lote 3B:** `clusterSkinTriangles()` greedy (`<= 8` huesos/batch, `nT <= 4096`, `numBones <= 128`) en `psppipe.cpp`; pools estáticos en BSS para `CAnimBlendAssociation` (`192` slots) y `CAnimBlendNode` (`256 × 32` nodos, 64 B aligned); `ANIM_COMPRESSION` activo en PSP-2000 + `s_ifpKfBuf[4096]` para lectura `.IFP` por lotes; `Nlerp` rápido sin `Acos/Sin`; `FrameUpdateCallBackOffscreenCompressed()`; escalonado de poseado (`>22 m` / `>36 m`) y tope de pases de colisión en `World.cpp`; `PreRender()` omite peds invisibles; `s_pspSortBuf` en BSS alineado a 16 B con 3 bandas Early-Z; `GU_SPRITES` (`drawSprites2DBatch`) para coronas y partículas (`s_pspPartSprites[64]`).
- **Presets de niebla / distancia (`PSP_FGP`, `psp.cpp` y `Timecycle.cpp`):**

  | ID | Preset | FG (m) | LOD (m) | `farClip` | `fogEnd` | `fogStart` | Veh (m) | Ped (m) | Dens | PropPx |
  |---:|---|---:|---:|---:|---:|---|---:|---:|---:|---:|
  | 0 | `LOW` | 105 | 200 | 210 | 192 | `0.45×` | 65 | 48 | 0.75 | 6.0 |
  | 1 | `MEDIUM` | 95 | 380 | 390 | 372 | `0.62×` | 78 | 56 | 0.90 | 6.2 |
  | 2 | `HIGH` | 160 | 420 | 430 | 412 | `0.62×` | 105 | 78 | 1.00 | 4.0 |
  | 3 | `DYNAMIC` | 95–160 | 320–580 | `+10 m` | `-8 m` | `0.45×` | 52–105 | 38–78 | 0.42–1.00 | 4.5–7.0 |
  | 4 | `PS2` | 160 | 580 | 590 | 572 | `timecyc` `[0.18, 0.48]` | 105 | 78 | 1.00 | 4.0 |
  | 5 | `PC` | 195 | 720 | 730 | 712 | `0.80×` | 120 | 85 | 1.00 | 3.0 |

  Techo aéreo (`camZ > 20 m`, heli o Skimmer): `FG <= 175 m`, `LOD <= 420 m`.

### 3. Luces LOD 2DFX clean-room (`Coronas.cpp`)
- Construidas una vez al cargar el mapa desde los `C2dEffect` propios (`AREA_MAIN_MAP`), sin archivos `.dat` externos (`PSP_2DF` / `LodLights`, default `ON`).
- BSS estático: `PSP_LOD_MAX_LIGHTS = 2560` (`40,960 B`), rejilla espacial `16×16` sobre `X ∈ [-1800, 1000]`, `Y ∈ [-1900, 1700]` (`1,024 B`), scratch `PSP_LOD_MAX_VISIBLE = 256` (`10,240 B`) — `52,224 B` totales, `0 B` heap/frame.
- Colapso de bombillas de semáforo, activación nocturna (`19:00–07:00`, retorno inmediato de día/cutscenes/interiores) y emisión en un solo batch `GU_SPRITES` vía `rw::psp::drawSprites2DBatch()`.

### 4. Iluminación nocturna, bloom, sombras y arreglo de agua
- **Luces nocturnas (`PSP_NLT` / `EnhancedLights`, default `ON`):**
  - `Timecycle.cpp`: reemplaza el clamp gris `0.24f`/`0.22f` por un piso de luminancia proporcional (`minLum = 0.15f` mundo / `0.16f` objetos, piso por canal `0.09f`).
  - `MBlur.cpp` + `pspdevice.cpp`: `neonBloom(alpha, thresh)` interpola día `(18, 148)` → noche `(40, 108)` (tope `alpha = 32` si `colourFilter == 3`); en `OFF` usa `(24, 0x3A)`.
  - `Shadows.cpp` + `Coronas.cpp`: estáticas `28 → 36 m` (`24 → 32` slots), dinámicas `22 → 26 m`, vehículo `15 → 22 m`, `StoreCarLightShadow()` activo desde `shadows >= 1` (`24 m` jugador / `22 m` NPC, ganancia RGB565 `~1.65×`), y boost en suelo mojado hasta `1.30×` tamaño / `1.45×` intensidad.
- **Arreglo de recorte del agua (`pspdevice.cpp`, `WaterLevel.cpp`):**
  - Clipper CPU exacto Sutherland-Hodgman de 5 planos en `im3DRenderIndexedPrimitive()` para `PRIMTYPETRILIST` en espacio mundo (`world == nil`), evitando descartes del guard-band de 12 bits del GE (`±2048 px` / `z < nearZ`) en quads de `64 m` / `128 m` / `256 m` (`7,680 B` BSS, `0 B` heap/frame, `0` símbolos `double`).
  - Desactivado el recorte `4:3` de `_GetCamBounds()` en `16:9` PSP, añadido margen `+128 m` a `EXTRAHUGE`, modo opaco `ONE/ZERO` igualado en `RenderTransparentWater()` cuando `detailWater == 0` (sin fondo marino), `setWaterWaveLayer(1)` restringido al agua cercana (`s_pspAllowWaveLayer`), `rsStateDirty = true` en `setWaterWaveLayer()`, y fallback opaco agua/niebla `60/40` si `gpWaterRaster == nil`.

### 5. Selector de Misiones endurecido y telemetría
- **`ScriptDebug.cpp` / `pspcheats.cpp`:** `CTheScripts::SwitchToMission(int32)` endurecido (`pNext` guardado, límite `4096` opcodes, limpieza de `OnAMissionFlag` y `MissionCleanUp`), overlay de 5 pestañas (`L + R + START`), 35 misiones, limpieza verificada de barreras (`$7120/$7124/$7128`), bloqueo de guardado `pspMissionSelectorUsed`, etiqueta `ms:<nombre>` y gracia de 12 s en el watchdog.
- **Telemetría (`psp_perf.log` / `ms0:/psp_crash.log`):** volcado de 3 líneas cada 120 cuadros (`F:/S:/D:`), un solo `sceIoWrite`, cero `malloc` por frame; `revccrash.prx` (embebido en `revccrash_prx.h`) + watchdog de 3 s + wrappers `sceIo*` para `abort`/`exit`/`__cxa_throw` + `holes[...]` en `ALLOC_FAIL` + `CUTSCENE_PIN`.

### 6. Resumen aproximado de logs en disco (PSP-2000 real, preset `MEDIUM`)
| Archivo `.log` (en disco) | Ventanas (120F) | FPS medio | FPS mín | `W` medio (ms) | `R` medio (ms) | `tC` CdStream (ms) | `H` mín (KB) | `ALLOC_FAIL` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `psp_perf.log` (21 dic, previo a Lote 2) | 65 | 24.55 | 14.7 | 7.29 | 23.71 | — | 2,097 | 2+ (ver `psp_crash.log`) |
| `psp_perf1.log` (22 dic, Lote 2) | 80 | 25.32 | 12.2 | 6.14 | 23.53 | — | 4,412 | 0 |
| `psp_perf3.log` (26 dic, Lote 2+3L) | 57 | 22.51 | 12.2 | 9.74 | 25.77 | 7.49 | 4,407 | 0 |
| `psp_perf4.log` (26 dic, Lote 3A) | 45 | 27.73 | 17.5 | 7.93 | 16.01 | 0.27 | 5,199 | 0 |

*(Nota: Lote 3B ~28.3 FPS de media y preset `HIGH` ~29.3 / 28.2 FPS con `CAR REFLECT` OFF/ON provienen de prompts de sesiones anteriores cuyos `.log` ya no están en disco. Los bloques recientes — Selector de Misiones, luces 2DFX, Night Lights, menú QoL y arreglo de agua — aún no tienen logs en hardware real.)*

### 7. Limitaciones conocidas
- 19 de 305 archivos `.obj` aún referencian helpers `double` por software (varios en rutas frías/logs; falta auditoría por función).
- La fragmentación del heap sigue produciendo múltiples bloques libres (`holes[3239/1113/752 >=64:32 n:32]` en `psp_crash4.log`).
- Sin videos FMV; los objetos aparecen por pop-in en vez de fade-in; PSP-1000 (32 MB) no soportada.

---

## Créditos y Licencias

- **Equipo reVC / re3** (Copyright © 2020–2026 `mrxenginner` y colaboradores de reVC) — motor de ingeniería inversa de *GTA: Vice City* (`LICENSE.md` en el repositorio upstream).
- **librw** por **`aap`** (Copyright © 2014 `aap`) — reemplazo de RenderWare bajo licencia MIT (ver `LICENSE_librw.txt`).
- **reVC-psp** (base V5.5, commit `0df9811`) por **`PSPNATIVEPORTS`** (`https://github.com/PSPNATIVEPORTS/reVC-psp`, `@PSPNATIVEPORTS` en Instagram/YouTube) — capa PSP, backend GE, audio, `pspconv` y `revccrash.prx`.
- **pspdev** — toolchain y SDK de Sony PSP.
- **Referencias conceptuales / clean-room (sin copiar código ni archivos externos):**
  - *Project2DFX* (`III.VC.SA.IV.Project2DFX` — estudio conceptual clean-room de coronas LOD 2DFX; sin código GPLv3 ni archivos `.dat`).
  - *CheatDevice* — inspiración visual/UX para el overlay en vivo.
  - *WidescreenFixesPack / GTAVC.FusionFix* — referencia para encuadre y `nearClip` en cutscenes.
  - *GTA: Vice City Stories* (PSP) — inspiración de controles.
- *Grand Theft Auto: Vice City* © Rockstar Games / Take-Two Interactive. Proyecto fan no oficial, no afiliado a Rockstar Games ni a Take-Two Interactive. No se incluye ningún dato del juego.
