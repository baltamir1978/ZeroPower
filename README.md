<p align="center"><img src="store/icon.png" width="96" alt="Icono de ZeroPower"></p>

<h1 align="center">ZeroPower</h1>

<p align="center"><b>Ahorro de batería y ajustes de energía para el M5Stack Cardputer Zero</b><br>En el lanzador del aparato se llama <b>Power</b>.</p>

<p align="center"><img alt="versión: 0.2.3" src="https://img.shields.io/badge/versi%C3%B3n-0.2.3-2E7D32"> <img alt="Cardputer Zero: Debian 13" src="https://img.shields.io/badge/Cardputer%20Zero-Debian%2013-E4002B?logo=debian&logoColor=white"> <img alt="LVGL: 9.5" src="https://img.shields.io/badge/LVGL-9.5-1F6FEB"> <img alt="tienda: CardputerZero" src="https://img.shields.io/badge/tienda-CardputerZero-555555"></p>

Ahorro de batería y ajustes de energía para el [M5Stack Cardputer Zero](https://docs.m5stack.com/)
(Raspberry Pi CM0, 512 MB, pantalla de 320×170, Debian 13). En el lanzador se llama **Power**.

El Cardputer Zero gasta unos **380-420 mA** sin hacer nada: con su batería de 1.750 mAh son
poco más de 4 horas. Buena parte se va en cosas que en un aparato de bolsillo no se usan (el
chip Ethernet USB interno, el escritorio para una pantalla HDMI, el Bluetooth, servicios de
red) y en el lanzador, que sigue funcionando y con el audio abierto aunque la pantalla esté
apagada. ZeroPower deja apagar cada cosa **para siempre** desde una pantalla, ver al momento
cuánto consume el aparato y **deshacerlo** todo igual de fácil.

<p align="center">
  <img src="screenshot/home.png" alt="Menú principal de Power" width="320">
  <img src="screenshot/battery.png" alt="Consumo y batería en directo" width="320">
  <img src="screenshot/profiles.png" alt="Perfiles enchufado y con batería" width="320">
  <img src="screenshot/hardware.png" alt="Ajustes de hardware" width="320">
  <img src="screenshot/saving.png" alt="Ahorro con la pantalla apagada" width="320">
</p>

## Qué hace

- **Battery**: el consumo de ahora (media de los últimos 30 s, del medidor de la batería
  bq27220), la carga, el voltaje y el tiempo que queda a ese ritmo, con el último minuto en
  barras. `R` empieza la media de cero: así se ve lo que ahorra cada ajuste. Debajo, **en qué
  posición está el interruptor USB** del lateral (ver más abajo): en amarillo si está en
  *Host*, que gasta más; en verde si está en *Slave*. Y a su derecha, la **RAM libre** (la que
  las apps pueden usar sin tirar de la swap) y la total.
- **Profiles** (desde la 0.2.0): un perfil para cuando está **enchufado** y otro para cuando va
  **con batería**, como en los portátiles. Con *Auto profiles* encendido, al enchufar o
  desenchufar el cargador (y tras 15 s quieto, para que un cable flojo no lo haga ir y venir)
  `zeropowerd` pone los ajustes del perfil que toca. De fábrica:

  | Ajuste | Enchufado | Con batería |
  |---|---|---|
  | CPU max speed | 1000 MHz | 800 MHz |
  | USB Ethernet | On | Auto-suspend |
  | Bluetooth | On | Off |
  | HDMI desktop | On | Off |
  | Status LED | On | Off |
  | Daily apt updates | On (actualiza mientras carga) | Off |
  | Screen timeout | 10 min | 2 min |
  | Quiet launcher | Off | On |

  Cada valor se cambia en la pantalla (`Z`/`C` elige la columna, `ENTER` el valor) y se guarda
  al momento en `~/.config/zeropower/profiles.conf`; si es el perfil de ahora, se pone ya. Con
  *Auto profiles* encendido, esos ajustes llevan una marca azul en las demás listas, y cambiarlos
  allí a mano también los guarda **en el perfil del modo de ahora** (como en un portátil): si
  enciendes el Bluetooth yendo con batería, el perfil de batería pasa a tenerlo encendido y no se
  pierde al enchufar y desenchufar. Wi-Fi,
  Tailscale, la memoria de la GPU y las salidas de 5 V no entran a propósito: cortar la red por
  sorpresa, reiniciar o dejar sin corriente un Cap. Si sudo pide contraseña, `zeropowerd` la
  pide en la pantalla en cuanto está encendida (con el teclado en exclusiva, para que lo tecleado
  no llegue a la app que haya debajo; `ESC` lo deja para otra vez; no se guarda). Viene apagado.
- **Network** (Wi-Fi, Tailscale, Bluetooth, Ethernet):
  - **Wi-Fi**: encendido o apagado (sin red, ni tienda, ni acceso remoto: pide confirmar).
  - **Tailscale** (pide confirmar).
  - **Bluetooth**: radio y servicio.
  - **USB Ethernet**: *On*, *Auto-suspend* (el chip duerme si no hay cable: ~100 mA menos) u
    *Off* (desactivado).
  - **Avahi (.local)**: el nombre `equipo.local` en la red; sin él, se entra por la IP.
  - **NFS client**: `rpcbind` y `nfs-blkmap`, para carpetas compartidas por red.
- **Ports** (escritorio HDMI, salidas de 5 V y LED):
  - **HDMI desktop**: el escritorio para una pantalla HDMI (`lightdm`); apagado libera RAM y
    CPU. El lanzador no depende de él. Mientras está apagado, ZeroPower deja una regla de
    polkit (`/etc/polkit-1/rules.d/50-zeropower-network.rules`) para que el lanzador pueda
    seguir cambiando de wifi y reiniciar o apagar desde Ajustes: sin el escritorio no hay sesión
    activa y NetworkManager y logind le pedirían una autenticación que no puede dar. Se quita al
    encenderlo o al desinstalar.
  - **Desk Mode unplug** (sólo con [Desk Mode](https://github.com/InstantComet/cz-desk-mode)):
    cierra su escritorio HDMI cuando el HDMI lleva 1, 5, 15 o 30 minutos desconectado (~55 MB
    de RAM). Lo que no se haya guardado en él se pierde: por defecto, *Keep desktop*.
  - **Grove 5V** y **GPIO 5V**: los 5 V del puerto Grove y de los pines GPIO (para los Caps).
    Al arrancar están apagados; una app para un Cap puede encender el de GPIO por su cuenta.
    Si se encienden aquí, se quedan encendidos también tras reiniciar. Sin nada enchufado
    gastan ~3 mA cada uno.
  - **Status LED**: el LED verde de actividad del módulo CM0 (~4 mA).
- **CPU** (velocidad, governor y memoria de la GPU):
  - **CPU max speed**: 1000 (de fábrica), 800 o 600 MHz; 1100 y 1200 sólo con un overclock
    (*CPU tuning*). Vale ya mismo y tras reiniciar (desde la 0.2.2 va por `cpufreq`, con
    `/etc/tmpfiles.d/zeropower-cpumax.conf`; antes era `arm_freq` en `config.txt` y al actualizar
    se pasa solo). Las apps van más lentas, pero los ratos de mucho trabajo gastan menos.
  - **CPU governor** (desde la 0.2.2): cómo elige la CPU su velocidad. *On demand* (de fábrica)
    sube rápido; *Conservative* sube poco a poco (gasta menos con trabajo ligero); *Schedutil*
    la decide el planificador; *Powersave* se queda en la mínima y *Performance* en la máxima.
    En reposo no cambia nada (medido: la CPU ya está a 600 MHz y dormida). Vale ya mismo y tras
    reiniciar (`/etc/tmpfiles.d/zeropower-governor.conf`).
  - **GPU memory**: la RAM que se reserva para el firmware de la GPU. La pantalla interna es
    un panel SPI que no la usa, pero la cámara y el vídeo sí (probado en el aparato):

    | GPU memory | RAM para Linux | Cámara (fotos y vídeo pequeño) | Vídeo HD (cámara a 1080p, Gallery al HDMI) |
    |---|---|---|---|
    | 16 MB | +48 MB | no | no |
    | 32 MB | +32 MB | sí | no |
    | 64 MB (de fábrica) | — | sí | sí |

    Vale tras reiniciar (la pista lo dice: *Needs restart*); es el único ajuste que lo necesita.
- **System** (servicios de fondo y la tarjeta SD):
  - **Daily apt updates**: los temporizadores `apt-daily` y `apt-daily-upgrade`; `apt` a mano
    sigue funcionando.
  - **Man page index**: el temporizador diario de `man-db`.
  - **Disk scrub timer**: `e2scrub_all`, que sólo revisa volúmenes LVM (la tarjeta no tiene).
  - **Logs in RAM**: el journal en memoria (menos escrituras en la tarjeta).
  - **SD card writes** (desde la 0.2.2): cada cuánto se escribe en la tarjeta lo pendiente, cada
    5 s (de fábrica) o cada 60 s (`commit=60` en la raíz, en `/etc/fstab` y al momento). Menos
    escrituras y menos veces que despierta la tarjeta; si se cuelga o se quita la batería, se
    puede perder el último minuto.
- **Sleep** (lo hace el servicio `zeropowerd`):
  - **Deep sleep** (desde la 0.2.2): con batería, la pantalla apagada y ninguna app abierta
    durante 10, 20, 30 o 60 minutos, apaga el Wi-Fi y Tailscale (unos 40 mA). Una tecla, encender
    la pantalla, abrir una app o enchufar el cargador los vuelven a encender (tarda unos
    segundos en reconectar). No cambia los ajustes de Wi-Fi y Tailscale: sólo los para mientras
    duerme, y si se reinicia dormido, al arrancar los vuelve a encender. Mientras duerme no hay
    acceso remoto. De fábrica, *Off*.
    Desde la 0.2.3 no se duerme mientras alguien usa el aparato por la red: una sesión de `ssh`
    (o un `rsync`/`scp`), alguien mirando la pantalla con ZeroRemote o tráfico de verdad por el
    Wi-Fi (más de unos 8 KB/s); la cuenta empieza de nuevo cuando deja de usarse. Ojo: una sesión
    de `ssh` olvidada abierta no le deja dormir.
  - **Screen timeout**: si la pantalla sigue encendida tras 1, 2, 5 (por defecto) o 10 minutos
    sin tocar una tecla, la apaga el propio servicio; la siguiente tecla la enciende. Es la red
    de seguridad para cuando el lanzador no la apaga (también dentro de las apps: si ves vídeos
    largos sin tocar nada, súbelo o ponlo en *Never*).
  - **Pause launcher**: con la pantalla apagada, pausa el lanzador, que no deja de repintar
    (~30 mA). Una tecla lo despierta. Si hay una app abierta no pausa nada.
  - **Sleep sound card**: con la pantalla apagada, aparca el audio del lanzador para que
    duerman la tarjeta de sonido y el amplificador (~40 mA).
  - **Saver delay**: cuánto tiene que llevar apagada la pantalla para los dos anteriores (3–60 s).
  - **Quiet launcher**: el lanzador sin sonido de teclas, siempre.
  - **Low battery off**: apaga ordenadamente al 5, 8, 10 o 15 % (tres lecturas seguidas). Antes
    pone un aviso en la pantalla («Battery empty — Switching off…») durante 10 s: si en ese
    rato se enchufa el cargador, no apaga. Al terminar de apagarse la pantalla se queda negra.
- **Danger Zone** (desde la 0.2.2, en rojo en el menú): **CPU tuning**, undervolt u overclock.
  Bajo tu responsabilidad: lee [Danger Zone](#danger-zone-undervolt-y-overclock) antes de tocarlo.

Cada ajuste se queda puesto en el propio sistema (servicios desactivados, una regla de `udev`,
`config.txt`, la radio del wifi), así que sobrevive a los reinicios sin que nada tenga que
volver a aplicarlo. Tres segundos después de cada cambio, la línea de abajo dice **cuánta RAM
ha liberado** (o gastado): «Bluetooth: On · RAM free -8 MB».

**Volver a fábrica**: en *Network*, *Ports*, *CPU*, *System* o *Danger*, `R` dos veces devuelve todos los ajustes del
sistema a como estaban antes de ZeroPower, sin desinstalarla. Las opciones de *Sleep* no
cambian. **Al desinstalar ZeroPower, también vuelve todo a como estaba.**


## Danger Zone: undervolt y overclock

> [!WARNING]
> **Bajo tu responsabilidad.** Cambiar el voltaje o la frecuencia del procesador puede colgar el
> aparato, hacer que no arranque o **corromper la tarjeta SD** (y perder lo que haya en ella). Un
> aparato que funciona bien con un valor puede fallar otro día, con calor o con otra carga. Si no
> sabes para qué lo quieres, déjalo en *Stock*. ZeroPower no usa `force_turbo` ni sube el voltaje
> más de 50 mV (`over_voltage=2`).

Vale **al reiniciar**: va en `config.txt`, que el firmware lee antes de arrancar Linux. Para
elegirlo hay que pulsar `ENTER` dos veces (la primera sólo avisa). Opciones, medidas en un
Cardputer Zero el 9-dic-2026 (pantalla apagada y Wi-Fi encendido; carga = los cuatro núcleos al
máximo):

| CPU tuning | `config.txt` | Voltaje | Reposo | Con carga | Temperatura con carga |
|---|---|---|---|---|---|
| Stock | — | 1,275-1,29 V | ~197 mA | 731 mA a 1000 MHz | 64 °C en 1 min |
| Undervolt −25 mV | `over_voltage=-1` | — | — | — | — |
| Undervolt −50 mV | `over_voltage=-2` | 1,25 V | igual (199-200 mA) | 720 mA a 1000 MHz, 601 a 800 (−2 a −5 %) | 62-67 °C |
| Overclock 1100 | `arm_freq=1100` | 1,294 V | ~211 mA (+14) | 853 mA (+17 %) | 77 °C en 2 min |
| Overclock 1200 | `arm_freq=1200` y `over_voltage=2` | 1,344 V | ~216 mA (+19) | 1004 mA (+37 %) | 77 °C en 1 min |

- **El firmware fija el voltaje al arrancar según la frecuencia máxima y no lo baja en reposo**:
  por eso el overclock gasta más también sin hacer nada, y el undervolt no ahorra en reposo.
  De 1,25 V no baja (con `over_voltage=-4` da lo mismo que con `-2`); `over_voltage_min` no
  hace nada en este aparato. Bajar de 600 MHz tampoco ahorra: en reposo la CPU está parada.
- El undervolt de −25 mV no se midió aparte (es la mitad del de −50).
- Con overclock, sube también *CPU max speed* a 1100 o 1200, o el tope lo dejará en 1000.
- Con carga larga, el overclock llega a los 80 °C a los que el procesador empieza a frenarse
  solo: sin disipador, en ratos largos rinde menos de lo que dice.

**Deshacerlo:**

1. Si arranca: *Danger Zone* → *CPU tuning* → *Stock* y reiniciar, o `R` dos veces en Network, Ports, CPU o System
   (vuelve **todo** a fábrica), o desinstalar ZeroPower. Por SSH:
   `sudo /usr/lib/zeropower/zeropower-helper set cpu_tuning stock && sudo reboot`.
2. **Si no arranca o se cuelga**: apágalo, saca la tarjeta SD y ponla en un ordenador. En la
   partición pequeña (`bootfs`, en FAT: se abre en Windows, macOS y Linux) edita `config.txt` y
   borra el bloque del final, desde la línea `# ZeroPower tuning: …` hasta `# ZeroPower end`,
   ambas incluidas. Guarda, expulsa la tarjeta y vuelve a ponerla. ZeroPower lo verá como *Stock*.

## El interruptor USB del lateral

El interruptor del lateral izquierdo (*Host* / *Slave*) no se puede mover por software, pero
cuenta mucho: en **Host** está encendido el hub USB interno, y con él el chip de red por cable,
el USB-A, el USB-C de salida y el USB de los Cap; en **Slave** el hub se desconecta y el
procesador deja de despertarse 8000 veces por segundo para atenderlo.

| Interruptor | Consumo (pantalla apagada, con ZeroPower) |
|---|---|
| Host | 286 mA |
| Slave | **198 mA** (−88 mA, −31 %: unas dos horas y media más) |

Si no usas nada por USB (pinchos, ratón, un receptor de radio, la red por cable), déjalo en
**Slave**. El Wi-Fi, el Bluetooth, la carga y los Cap que van por los pines del bus (SPI, I²C,
UART: LoRa, GPS, CC1101, NFC…) funcionan igual. ZeroPower lo enseña en la pantalla *Battery*.

## Teclas

| Dónde | Tecla | Qué hace |
|---|---|---|
| Todas | `Fn`+`H` · `Fn`+`J` · `T` | Ayuda · captura · claro/oscuro |
| | `Esc` / mantener `Esc` | Atrás / salir |
| Menú (rejilla de 4×2) | `F` `X` `Z` `C` · `ENTER` | Moverse por los iconos · abrir |
| Ajustes | `F` / `X` | Elegir ajuste |
| | `ENTER` (o `Z` / `C`) en un interruptor | Encender / apagar al momento (Wi-Fi y Tailscale piden pulsar otra vez para apagar) |
| | `Z` / `C` en uno de varias opciones | Elegir valor (queda marcado con `•`) |
| | `ENTER` | Aplicar el valor elegido (sin elegir, pasa al siguiente) |
| | `Esc` | Descartar lo elegido / volver |
| | `R` dos veces (Network, Ports, CPU, System) | Todos los ajustes del sistema a como venían de fábrica |
| Contraseña | letras, `Shift`, `Sym` · `ENTER` · `Esc` | Escribirla · confirmar · no cambiar nada |
| Battery | `R` | Empezar la media de cero |

## Cómo funciona

- **La app** corre como tu usuario. Lee el estado real con
  `/usr/lib/zeropower/zeropower-helper status` (sin root).
- **Para cambiar algo** llama a `sudo -n /usr/lib/zeropower/zeropower-helper set <ajuste> <valor>`,
  con el `sudo` sin contraseña que el usuario del aparato ya trae de fábrica (lo pone el
  Raspberry Pi Imager). Si tu usuario necesita contraseña para sudo, la app la pide en
  pantalla y repite el cambio con `sudo -S`: la contraseña va por la entrada estándar (nunca
  en la línea de órdenes), no se guarda y se borra de la memoria al acabar; sudo la recuerda
  unos minutos, como en un terminal. ZeroPower **no instala ningún fichero de sudoers** ni da
  permisos nuevos; un usuario sin sudo no puede cambiar nada. El ayudante es un script de
  bash corto que acepta una lista cerrada de ajustes y valores; la primera vez que cambia
  algo guarda su valor original en `/var/lib/zeropower/original/` para poder devolverlo
  (`zeropower-helper restore`, que se ejecuta al desinstalar).
- **`zeropowerd`** es un servicio del sistema que corre **como el usuario del aparato**
  (`User=1000`, el del lanzador), no como root. Lee sus opciones de
  `~/.config/zeropower/power.conf`, que la app reescribe. Duerme esperando al teclado y mira
  el brillo cada segundo y la batería cada 20 s.

Ver lo que hace: `journalctl -u zeropowerd -f`.

## Medidas

Las del autor de cz-battery-saver en un Cardputer Zero (pantalla al 30 %, wifi conectado),
que son las que motivaron cada ajuste:

| Cambio | Consumo |
|---|---|
| Tal cual | ~416 mA |
| Ethernet USB en auto-suspend | ~311 mA |
| + audio del lanzador aparcado | ~277 mA |
| Pantalla apagada + lanzador en pausa (con lo anterior) | ~233 mA |

En el Cardputer de este repositorio, tal cual y en reposo: **378 mA** (wifi, brillo al 100 %).
Las aplicaciones hechas con la plantilla oficial además tenían un núcleo de la CPU al 100 %
mientras estaban abiertas (arreglado en esta y en las demás apps de este autor).

### El límite físico: voltaje y duración con este hardware

Medido en ese mismo Cardputer el 9-dic-2026, con ZeroPower 0.2.2. Hay un suelo que ningún ajuste
puede bajar, porque lo pone el propio hardware:

- **En reposo quedan ~175 mA que no se pueden quitar.** Con la pantalla apagada, el Wi-Fi y
  Tailscale apagados (*Deep sleep*), el lanzador en pausa y el audio parado, el consumo baja a
  ~175 mA. Parar más software ya no cambia nada: las veces que se despierta la CPU pasan de 216
  a 45 por segundo y el consumo sólo baja 4 mA. Lo que queda es el hardware encendido: el módulo
  CM0 y su RAM, los reguladores y el convertidor de la batería (con sus pérdidas), el panel de la
  pantalla aunque la luz esté apagada, el códec de audio, el teclado, el sensor de movimiento y
  el propio medidor de la batería.
- **No hay suspensión.** La Raspberry Pi no tiene un modo de dormir con la RAM en espera, como
  un móvil o un portátil: o está encendida o está apagada. Por eso el reposo nunca baja de ese
  suelo.
- **No se pueden apagar núcleos.** Este kernel no deja apagar CPUs (`/sys/devices/system/cpu/cpuN/online`
  lo rechaza incluso como root). Tampoco haría falta: en reposo los cuatro están parados.
- **La frecuencia no cuenta en reposo.** A 600, 800 o 1000 MHz, y con cualquier *governor*, el
  reposo gasta lo mismo: la CPU está parada casi todo el tiempo. Bajar de 600 MHz no está
  soportado y no ahorraría. La frecuencia sólo pesa cuando hay trabajo.
- **El voltaje tiene un suelo de 1,25 V.** El firmware fija el voltaje de la CPU al arrancar,
  según la frecuencia máxima (1,275-1,29 V de serie), y no lo baja en reposo. El undervolt lo deja
  en 1,25 V y de ahí no pasa (−100 mV da lo mismo que −50). Por eso el undervolt ahorra un 2-5 %
  con carga y nada en reposo. Y por lo mismo el overclock gasta más también en reposo (ver
  [Danger Zone](#danger-zone-undervolt-y-overclock)).
- **La batería es de 1.750 mAh** (lo que dice el medidor, igual que su capacidad de diseño). Con
  *Low battery off* al 5 % quedan unos 1.660 mAh útiles. Cuando se va gastando, su voltaje baja
  (de ~4,2 a ~3,4 V) y, para la misma energía, el aparato tira de más corriente: los mismos
  ajustes marcan unos mA más con la batería baja que con la batería llena.

Lo que dura una carga completa en cada caso, más o menos (1.660 mAh útiles entre el consumo):

| Uso | Consumo | Duración |
|---|---|---|
| Pantalla apagada, *Deep sleep* (Wi-Fi y Tailscale fuera), interruptor USB en *Slave* | 165-180 mA | **~9-10 h**, el máximo posible |
| Pantalla apagada, Wi-Fi encendido, *Slave* | 190-200 mA | ~8,5 h |
| Pantalla apagada, Wi-Fi encendido, interruptor en *Host* | ~280 mA | ~6 h |
| Pantalla encendida al 100 %, sin hacer nada (de serie) | ~380 mA | ~4,5 h |
| CPU al máximo a 1000 MHz, pantalla apagada | ~730 mA | ~2,3 h |
| CPU al máximo con overclock a 1200 MHz | ~1.000 mA | ~1,7 h |

Más allá de ~10 horas en reposo sólo se llega con más batería o con otro hardware. Lo que más
cambia la duración en el día a día es la pantalla (su luz ronda los 150 mA), el interruptor USB
(88 mA) y el Wi-Fi (~35 mA).

## Sistemas compatibles

Sólo para el **sistema oficial del Cardputer Zero** (Debian 13 con el lanzador `APPLaunch`):
ZeroPower pausa ese lanzador, usa systemd, logind y polkit, y deshace lo que cambia contando
con lo que trae ese sistema. No está pensado ni probado para otros sistemas hechos para el
aparato:

- **[Kali Cyberdeck](https://github.com/on-my-machine-works/kali-on-cardputerzero)**: su
  interfaz (`czctl`) ya apaga la pantalla, bloquea el teclado y regula la CPU por su cuenta, y
  `APPLaunch` sólo funciona mientras se abre desde su menú. Los dos se pisarían: mejor no
  instalarlo allí.
- **[CPZ-Alpine](https://github.com/kkazakov/cardputer-zero-alpine-linux)**: no tiene `apt`,
  systemd ni polkit, así que el `.deb` no se instala y el servicio no podría funcionar.

## Instalar

La forma más fácil es la **tienda de apps** del propio Cardputer Zero. También se puede bajar el `.deb` de la última versión de **[Releases](../../releases/latest)** e instalarlo:

```sh
sudo apt install ./ZeroPower_<versión>_rev1_arm64.deb
```

Desinstalar (devuelve todos los ajustes): `sudo apt remove zeropower`.

## Compilar

```sh
Tools/compilar.sh pruebas     # simulador de escritorio (SDL2) y pruebas
Tools/compilar.sh deb         # dist/ZeroPower_<versión>_rev1_arm64.deb para el aparato
Tools/compilar.sh simulador   # abre el simulador en este escritorio (X11)
```

Usa Docker si lo hay y, si no, las herramientas de la máquina (las de `Tools/Dockerfile`). En
el simulador no está el ayudante: la app simula el sistema en memoria.

## Créditos y licencia

- Hecha sobre la [plantilla oficial](https://github.com/CardputerZero/Template) del Cardputer
  Zero (MIT, © M5Stack CardputerZero Community), con LVGL (MIT) e iconos Phosphor (MIT; ver
  `assets/fonts/LICENSE.txt`).
- La RAM libre en directo, lo que libera cada ajuste y volver a fábrica desde la app vienen de
  [ZeroOptimize](https://github.com/sukoshi1507/zeroptimize) de sukoshi1507 (MIT); el código
  es propio.
- Las ideas del ahorro con la pantalla apagada, el audio del lanzador y el Ethernet en
  auto-suspend, y sus medidas, son de
  [cz-battery-saver](https://github.com/InstantComet/cz-battery-saver) de InstantComet (MIT).
  El código de ZeroPower es propio.
- El código es MIT (ver `LICENSE`).

## Estado

**0.1.9** (2-dic-2026): RAM libre en *Battery* y tras cada cambio; `R R` vuelve a fábrica;
*GPU memory* avisa de lo que deja de funcionar con 16 y 32 MB (cámara y vídeo HD).
**0.1.8** (1-dic-2026): reiniciar y apagar desde Ajustes con el escritorio HDMI apagado.
**0.1.4** (24-nov-2026): la pantalla *Battery* dice en qué posición está el interruptor USB y lo que ahorra *Slave* (medido: 88 mA). **0.1.3** (22-nov-2026): *Screen timeout*; las apps abiertas ya no se confunden con un `nmcli` terminado del lanzador; el registro dice por qué despierta. **0.1.2** (20-nov-2026): sin fichero de sudoers y `zeropowerd` como servicio del sistema con el usuario del aparato (lo exige la tienda). **0.1.1**: los ajustes de sí/no son interruptores, como en iOS. **0.1.0**: primera versión. Probada en el simulador; en el aparato, el ayudante
lee bien el estado del sistema. Falta probar en el aparato cada ajuste y el servicio.
