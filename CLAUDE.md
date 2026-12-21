# ZeroPower

Ahorro de batería y ajustes de energía para el **M5Stack Cardputer Zero** (Raspberry Pi CM0,
512 MB, pantalla de 320×170, Debian 13 arm64). En el lanzador se llama **Power**. Qué hace y
cómo se usa está en `README.md`; aquí va lo que hace falta para tocarla.

No es una app de Android: de `~/CLAUDE.md` valen el estilo (comentarios, documentación y
commits en español explicando el porqué; pocas dependencias; lógica pura con pruebas), que el
repositorio es **público** (ni secretos ni datos personales) y la entrega; lo de Gradle, firma
y GrapheneOS no aplica. **La interfaz está en inglés** (va a la tienda), como ZeroGallery.

## Compilar y comprobar

```sh
Tools/compilar.sh pruebas   # simulador (SDL2) + ctest; tiene que pasar
Tools/compilar.sh deb       # dist/ZeroPower_<versión>_rev1_arm64.deb
Tools/compilar.sh simulador # abre el simulador en este escritorio (X11)
```

- `.cache` es un enlace a `~/.local/share/cardputer-zero-sdk` (LVGL y el *sysroot*, uno por máquina para todas las apps Zero; ver `~/Proyectos/CLAUDE.md`). En un clon nuevo: `mkdir -p ~/.local/share/cardputer-zero-sdk && ln -s ~/.local/share/cardputer-zero-sdk .cache`; si está vacío, la primera compilación lo descarga ahí.
- **Probar sin pantalla**: simulador bajo `Xvfb :99 -screen 0 900x600x24`
  (`SDL_RENDER_DRIVER=software`), teclas con `xdotool key --window`, captura de 320×170 con
  `import -window root -crop 320x170+287+118 +repage`. Sin el ayudante instalado la app simula
  el sistema en memoria (`PowerControl::simulated`). Para no tocar tu `~/.config`, lanzar con
  `XDG_CONFIG_HOME=<carpeta>`.
- **El aparato** es `cpzero` en Tailscale. Se mide el consumo con
  `/sys/class/power_supply/bq27220-0/current_now` (µA, **negativo al descargar**), media de
  30 s, desenchufado.

## De dónde viene

- **Base**: ZeroGPS (que viene de la plantilla oficial), con sus arreglos: el bucle de LVGL que
  duerme de verdad (`lv_delay_set_cb`), todas las letras en evdev y `set_page_handlers(owner…)`.
- **Ideas y medidas**: [cz-battery-saver](https://github.com/InstantComet/cz-battery-saver)
  (MIT) — pausar el lanzador con la pantalla apagada, aparcar su audio, Ethernet USB en
  auto-suspend, apagado con batería baja. **El código es propio**; se le da crédito en el README
  y en la ficha. El gist de optimización de TheKiwil **no tiene licencia: no se copia nada de
  él** (lo que coincide es configuración estándar de Debian/Raspberry Pi).

## Cómo está hecha

- **`src/model/`** (puro, con `tests/power_model_test.cpp`): `power_settings` (catálogo de
  ajustes con título, ayuda, opciones y quién los aplica; `key=value`; opciones del servicio)
  y `power_logic` (media del consumo, horas que quedan, `LowBatteryGuard`, `IdleTracker`,
  `ScreenTimeout`).
- **Ajustes del sistema**: el sistema es la fuente de verdad. `packaging/zeropower-helper`
  (bash, se instala en `/usr/lib/zeropower/`): `status` sin root; `set <ajuste> <valor>` y
  `restore` con root, por `sudo -n` con el sudo sin contraseña que trae el usuario del aparato
  (`bruno ALL=(ALL) NOPASSWD:ALL` en `90-cloud-init-users`, del Imager). Si sudo pide
  contraseña (`classify_sudo` en `src/model/sudo_password.h`), `SettingsScreen` la pide encima
  de la lista y `PowerControl::apply` repite con `sudo -S -p ""`, pasándola por la entrada
  estándar de `run_process` y borrándola al acabar (`SecretInput`, `wipe`). En el simulador se
  prueba con `ZEROPOWER_SIMULATE_SUDO=<clave>`. Para teclearla, `linux_input` entiende Shift
  y la capa Sym del Cardputer (lee `/usr/share/keymaps/tca8418_keypad_m5stack_keymap.map`), y
  la T no cambia el tema mientras se escribe (`set_text_entry`). **La tienda no deja
  instalar sudoers** (ni en `/etc/sudoers.d` ni desde los scripts: busca `/etc/sudoers`), ni
  polkit. Guarda el original de cada ajuste en `/var/lib/zeropower/original/` y `restore`
  (en el `prerm`) lo devuelve. **No hay servicio de root al arrancar** (la tienda rechaza
  servicios de root): todo queda puesto en el sistema (servicios, reglas de udev
  `70-zeropower-ethernet.rules` y `70-zeropower-leds.rules`, `config.txt`, la radio del wifi,
  un *drop-in* de journald). Las salidas de 5 V (`grove_5v_out`, `ext_5v_out`) y el LED `ACT`
  son LEDs en `/sys/class/leds`; `restore` deja las de 5 V como estén y sólo quita su regla.
  `cpu_max` escribe `scaling_max_freq` ya y `arm_freq` en `config.txt` para el arranque.
  Los servicios van de uno en uno (`SERVICE_KEYS`, cada uno con sus unidades en
  `service_units`); `extra_services` (todos a la vez, de la 0.1.3) ya no sale en `status`,
  pero se acepta y `restore` lo deshace (`RESTORE_KEYS`).
- **`zeropowerd`** (`src/daemon/`): servicio **del sistema** en `/usr/lib/systemd/system/`
  con `User=1000` y `XDG_RUNTIME_DIR=/run/user/1000` (la tienda sólo admite unidades ahí, con
  el nombre del paquete y que no corran como root; una unidad de usuario en
  `/usr/lib/systemd/user` la rechaza). Apagar: `systemctl poweroff` y, si polkit no lo deja
  desde un servicio, `sudo -n`.
  Opciones en `~/.config/zeropower/power.conf` (la app lo reescribe con temporal + rename; el
  servicio mira el `mtime` cada 3 s). Duerme en `poll()` sobre el teclado (1 s de tope).
  Pantalla apagada = `/sys/class/backlight/backlight/brightness` a 0 durante `idle_delay` s →
  `pactl` mueve los flujos del lanzador a un `module-null-sink` (`idle_audio`) y `SIGSTOP` al
  lanzador (`idle_launcher`; el antiguo `idle_saver` aún se lee) (no si tiene
  hijos vivos: una app abierta; los zombis no cuentan). Tecla o brillo > 0 → `SIGCONT` y el
  audio vuelve. Con la pantalla encendida y `screen_timeout` s sin teclas, el servicio escribe
  brillo 0 (el usuario está en el grupo `video`) y la tecla siguiente devuelve el que había.
  Al pararse lo deja todo como estaba (salvo al apagar por batería: no enciende la pantalla).
- **App**: `SettingsScreen` es la misma lista para los tres grupos (Hardware, Services,
  Power saving): 5 filas a la vista y, con más, se desplaza con una barra a la derecha; la
  pista añade *Needs restart* a los ajustes con `needs_reboot` (hoy sólo `gpu_mem`). Lee y
  aplica en un hilo (`PowerControl`). `BatteryScreen`: media de 30 s y
  barras del último minuto.
- `platform::run_process` lanza sin shell (lista de argumentos).

## Hardware y medidas (cpzero, 20-nov-2026)

- Pantalla interna: panel SPI `panel-mipi-dbi` (`card1-SPI-1`), 320×170 RGB565: no usa la
  GPU. `gpu_mem=64` de fábrica; 16 basta para la pantalla, pero con 16 el firmware es el
  recortado (`start_cd`) y no hay decodificador de vídeo por hardware: ZeroGallery (0.6.1) lo usa
  para mandar vídeo al HDMI si está, y **necesita 64**: con 32 el decodificador aparece pero el
  firmware no puede crearlo («Not enough GPU mem?», probado el 25-nov-2026). **La cámara**
  (IMX219, `rpicam-still`/`rpicam-vid`, 2-dic-2026): con 16 no arranca («rpicam-apps currently
  only supports the Raspberry Pi platforms»: el firmware recortado no la ve); con 32, fotos y
  vídeo a 640×480 sí, pero a 1080p «failed to start output streaming»; con 64, todo. Por eso
  las opciones dicen «16 MB, no camera» y «32 MB, no HD video». Bruno lo prefiere y `cpzero` volvió a 64 el 25-nov-2026
  (puesto desde la propia app y reiniciado).
- Ethernet USB interno: `0fe6:9900` (SR9900A) en `1-1.1`, detrás de un hub Genesys.
- Bluetooth por UART (`hci0`); la radio ya venía bloqueada por rfkill.
- Consumo en reposo, desenchufado: **378 mA** con pantalla y lanzador (brillo 100 %, wifi);
  con la pantalla apagada y `zeropowerd` (lanzador en pausa, audio aparcado) **301 mA**;
  **+ Ethernet auto-suspend 209 mA**; Ethernet off, escritorio HDMI off y Bluetooth off no
  bajan más el consumo (sí liberan RAM: de 235 a 221 MB usados).

## Versiones y entrega

- Versión en `project(... VERSION x.y.z)` de `CMakeLists.txt` y en `app-builder.json`, a la vez.
- El `.deb` se copia a `~/Documentos/Software/ZeroPower-<versión>.deb`, sustituyendo al anterior.
- Commit en `main` con mensaje en español que empieza por la versión, y push.
- Tienda: `../AppBuilder/czdev publish --deb dist/…` (ver la memoria `cardputer-zero-apps`);
  la primera publicación pide un vídeo en el aparato (**sin metadatos de ubicación**).
  Icono: `Tools/generar_icono.py`.

## El interruptor USB (Host/Slave)

Medido el 24-nov-2026 en `cpzero`, desenchufado, con la **pantalla apagada y el lanzador en
pausa** por ZeroPower y sus ajustes puestos (media de un minuto de `current_now`). Para saber si
la pantalla está apagada hay que mirar `brightness` (ZeroPower la apaga poniéndola a 0), no
`bl_power`, que sigue en 0:

| Interruptor | Consumo | Interrupciones USB/s |
|---|---|---|
| Host (hub encendido) | 286 mA | 8028 |
| Slave (hub desconectado) | 198 mA | 0 |

En Slave se desconecta el hub GL852G y con él el chip Ethernet USB (0fe6:9900), el USB-A, el
USB-C de salida y el USB de los Cap: el controlador del CM0 se queda sin dispositivos y deja de
despertar al procesador 8000 veces por segundo. Son 88 mA menos (31 %), unas dos horas y media
más de batería. La carga funciona igual en las dos posiciones. Por software se sabe la
posición: en Slave `lsusb` sólo ve el root hub. Desde la 0.1.4 la pantalla *Battery* lo
enseña (`power::usb_switch_state`: Host si en `/sys/bus/usb/devices` hay algo que no sea un root
hub `1d6b`).

## Estado

- **0.2.3 (21-dic-2026): de la revisión general del código.** Release v0.2.3 y **enviada a la tienda: [#1847](https://github.com/CardputerZero/packages/pull/1847)**.
  - **Deep sleep no corta la red a quien la usa**: `network_use()` en zeropowerd (cada 20 s, sólo
    con Deep sleep activado) mira sesiones remotas de logind (`/run/systemd/sessions/*` con
    `REMOTE=1` y sin `STATE=closing`: ssh, rsync, scp), `clients=` del estado de ZeroRemote y el
    tráfico de `wlan0` (`power::NetworkActivity`, ≥ 8 KB/s de media). Cuenta como «app abierta»:
    no deja contar. Sólo impide **entrar**; ya dormido no lo despierta (una sesión colgada lo
    tendría despertándose). Una sesión ssh olvidada no le deja dormir: sale en el registro
    («deep sleep: held off (remote session)»).
  - **«No apagues la pantalla»**: una app escribe su PID en
    `$XDG_RUNTIME_DIR/zeropower-keep-screen` y mientras el fichero exista y el proceso viva, el
    tiempo de pantalla no cuenta (`power::keep_screen_pid`, mirado cada 5 s). Lo usa ZeroGallery
    ≥ 0.8.1 mientras corre un vídeo. Con la pantalla ya apagada no la enciende.
  - **Batería baja sin permiso para apagar**: si fallan `systemctl poweroff` y `sudo -n`, se quita
    el aviso y se despierta lo pausado (antes se quedaba todo congelado); lo vuelve a intentar al
    minuto.
  - **Probada en `cpzero` el 21-dic-2026** (instalada): con Deep sleep a 10 min, sin sesión
    remota se durmió a los 10 min (≈175 mA) y despertó con una tecla; con una sesión ssh abierta
    700 s no se durmió («held off (remote session)»). Con la galería abierta y el fichero de
    aviso, la pantalla siguió encendida 115 s (tiempo de pantalla, 60 s) y al quitarlo se apagó.
    El tope de CPU **sí** se aplica al arrancar (800 MHz puesto y leído): la sospecha de la
    revisión no era cierta. Lo de batería baja sin permiso, sin probar (no se puede provocar).
    Ojo al probar: **`deep_sleep` sólo admite 0, 10, 20, 30 o 60**; otro valor lo deja apagado. Y
    un proceso lanzado desde ssh con `nohup` sigue dentro de la sesión (cuenta como sesión
    remota): para pruebas sin sesión, `systemd-run --user`. Una sesión de menos de 20 s puede no
    verse (se mira cada 20 s). Sin app abierta, quien apaga la pantalla es el lanzador, no ZeroPower.
- **0.2.2 (9-dic-2026): CPU governor, Deep sleep, interfaz nueva y más.** Release v0.2.2 y **enviada a la tienda: [#1454](https://github.com/CardputerZero/packages/pull/1454)**. Bruno pidió repasar la app para
  ahorrar más. Medido en cpzero (pantalla apagada, con batería, interruptor USB en Slave): **~192 mA
  en reposo**; el governor no cambia nada en reposo (ondemand, conservative, schedutil y powersave
  dan lo mismo: la CPU ya está a 600 MHz y dormida), pausar lanzador y audio sólo 4 mA (el perfil
  de batería ya silencia el lanzador) y este kernel no deja apagar núcleos (`cpuN/online`: permiso
  denegado incluso como root). Nuevo ajuste **CPU governor** (Hardware y perfiles: enchufado
  ondemand, batería conservative): el ayudante lo escribe en `scaling_governor` y, para el arranque,
  en `/etc/tmpfiles.d/zeropower-governor.conf` (ondemand = de fábrica, sin fichero). `zeropowerd`
  pasa de 22 a 3 *ticks* de CPU por minuto en reposo: interrupciones del teclado en
  `/sys/kernel/irq/<n>/per_cpu_count` en vez de `/proc/interrupts`, poll de 2 s con la pantalla
  apagada (0,3 s sólo si otra app tiene el teclado), la app abierta cada 2 s, los no-teclados no se
  reabren cada 5 s y del medidor sólo `status`/`capacity` (`read_battery_brief`: cada fichero es una
  consulta I²C). Probado en cpzero: el perfil de batería puso conservative y una tecla enciende la
  pantalla. Lo que más gasta en reposo y no es de ZeroPower: el lanzador (~0,9 % de CPU), PipeWire
  (~0,6 %), tailscaled (~0,3 %), el Wi-Fi (~27 interrupciones/s) y ZeroRemote con todo apagado (~0,2 %).
  - **Deep sleep** (`deep_sleep`, Power saving, minutos; Bruno lo pidió con 30): con batería, la
    pantalla apagada y sin app abierta (`power::DeepSleep`, con pruebas), `zeropowerd` llama a
    `zeropower-helper sleep-enter` (para `tailscaled` y `nmcli radio wifi off`, apuntando en
    `/var/lib/zeropower/deep-sleep` lo que estaba encendido) y, con una tecla, la pantalla, una app
    o el cargador, a `sleep-leave`. NetworkManager recuerda la radio apagada tras reiniciar: por eso
    la marca va en /var/lib y el servicio llama a `sleep-leave` al arrancar (y al pararse, y
    `restore`). Medido en cpzero (10 min, tecla simulada por `event3`): **198 → 165 mA** en reposo
    (−33 mA, ~17 %: de ~8,8 a ~10,6 h con la batería entera) y a los **4 s** de la tecla vuelven Wi-Fi,
    red y Tailscale. En cpzero queda en 30 min. **Desglose** (otro día, batería más baja, por eso
    más mA): normal 214 → Deep sleep 179 → + lanzador en pausa 176 → + PipeWire parado 175 mA. Con
    el software casi parado (interrupciones del temporizador de 216 a 45/s) sólo bajan 4 mA: los
    ~175 mA restantes son el hardware en reposo (CM0 y su RAM, reguladores, panel, códec, teclado,
    IMU, medidor). Con la batería más baja, el mismo consumo en vatios son más mA.
  - **SD card writes** (`sd_writes`, Services): `commit=60` en la raíz (`/etc/fstab` con awk sólo en
    la línea de «/», `daemon-reload` y `remount`). Probado en cpzero ida y vuelta (`findmnt --verify`
    sin avisos). En cpzero quedan puestos este y *Logs in RAM*.
  - **CPU tuning** (`cpu_tuning`: stock, uv1, uv2, oc1100, oc1200; `risky`: doble ENTER con aviso
    en rojo). Bloque `# ZeroPower tuning … # ZeroPower end` al final de `config.txt` (vale al
    reiniciar). Medido en cpzero con reinicios: el firmware fija el voltaje según `arm_freq` y
    **no lo baja en reposo** (1,275 V a 600 y a 1000 MHz); `over_voltage_min=-2` no hace nada
    (1,2875 V); `over_voltage=-2` → 1,25 V y `-4` también 1,25 V (suelo). Reposo igual; con carga
    731 → 720 mA a 1000 MHz y 632 → 601 a 800. Overclock 1100 (sin `over_voltage`: el firmware
    pone 1,294 V) → reposo +14 mA, carga 853 mA, 77 °C en 2 min; 1200 con `over_voltage=2` (1,344 V)
    → reposo +19 mA, carga 1004 mA, 77 °C en 1 min. Estables en esas pruebas, sin `throttled`.
    Disclaimer y cómo deshacerlo en el README. cpzero queda en Stock. Va en su propio grupo,
    **Danger Zone** (`Group::Danger`, `AppPage::Danger`, sexta entrada del menú en rojo, tarjetas a
    18 px; la fila elegida también en rojo): lo pidió Bruno. En reposo el undervolt no cambia nada
    (199-200 mA frente a 197-202 de serie).
  - **CPU max speed ya no va en `config.txt`** (era `arm_freq`: con el perfil de batería al
    arrancar, enchufado no podía pasar de 800 hasta reiniciar, y chocaba con el overclock): va
    por `scaling_max_freq` y `/etc/tmpfiles.d/zeropower-cpumax.conf` (cpufreq está dentro del
    kernel: existe al correr tmpfiles), con el valor pedido en `/var/lib/zeropower/cpu_max`.
    Opciones 1100/1200 para el overclock (el kernel las deja en la máxima si no lo hay).
    `sync` (postinst) pasa el bloque viejo `# ZeroPower / arm_freq=` al sistema nuevo: probado en
    cpzero. Bajar de 600 MHz no se ofrece (no ahorra: en reposo la CPU está parada).
  - **Interfaz nueva** (Bruno: «no me gusta»: sosa, mal organizada, letra pequeña y mucho texto;
    eligió la rejilla de iconos). Menú en **rejilla de 4×2** (`HomeScreen`): un cuadrado de color
    con un icono de Phosphor Fill 2.1 en blanco por apartado (códigos en `kEntries`; los nombres
    de Phosphor no están en la fuente, se sacaron de `@phosphor-icons/web@2.1.1/src/fill/style.css`),
    Z/C a los lados y F/X cambia de fila (`kMenuColumns`). **Apartados nuevos** (`Group` y
    `AppPage`): Battery, Profiles, Sleep (el antiguo Power saving), Network (Wi-Fi, Tailscale,
    Bluetooth, Ethernet, Avahi, NFS), Ports (HDMI desktop, Desk Mode, 5 V, LED), CPU (velocidad,
    governor, GPU), System (apt, man, e2scrub, logs, SD) y Danger. Listas con filas de 22 px y
    letra de 16/15 (antes 17 px y 13) y **una sola línea abajo**: la pista del ajuste
    desplazándose (`LV_LABEL_LONG_SCROLL_CIRCULAR`) o el estado; al cambiar de fila vuelve la
    pista. Profiles igual (4 filas de 23 px; cabecera «Now: On battery ✓/…/!»). Capturas de la
    ficha rehechas. Probado en el simulador (tema claro y oscuro) y en cpzero (con el lanzador en
    pausa y la app lanzada a mano).
  - **Lo cambiado a mano va al perfil** (Bruno vio que los perfiles «pisaban» Network: con Auto
    profiles, zeropowerd deshacía al enchufar o desenchufar un cambio hecho en las listas). Con
    Auto profiles, `SettingsScreen::run_apply` guarda el valor de un `is_profile_key` en el perfil
    del modo de ahora (`platform::current_power_source`: el `source` de zeropowerd o, si no, el
    medidor) y lo dice en la línea de abajo; esas filas llevan el icono de Profiles en azul junto
    al nombre y la pista empieza por «In profiles: …». `src/platform/profiles_store` (cargar y
    guardar profiles.conf, el estado de zeropowerd) es común con ProfilesScreen. Probado en el
    simulador.
  - **Wi-Fi power save: no se añade.** Probado en cpzero reconectando con `802-11-wireless.powersave`
    2 (desactivado) y 3 (activado): 193-196 mA de mediana en los tres casos. `nmcli device reapply`
    no puede cambiarlo: hay que reconectar (`nmcli connection up`).

- **0.2.1 (9-dic-2026): Battery lee en un hilo aparte** (lo prometido en
  [#4](https://github.com/baltamir1978/ZeroPower/issues/4): a detonation se le colgaba la pantalla
  Battery). `BatteryScreen::Sampler` busca el medidor y lee batería, USB y `/proc/meminfo` una vez
  por segundo en su hilo; la pantalla recoge la última lectura cada 250 ms y sólo repinta si hay
  una nueva. El hilo se comparte con `shared_ptr` y se suelta (`detach`) al salir: si una lectura
  se queda colgada, ESC vuelve al menú igual y el hilo acaba cuando termine. Hasta la primera
  lectura dice «Reading the battery gauge…». Probado en el simulador y en cpzero (con el lanzador
  en pausa, la app lanzada a mano y teclas por `event3`).

- **0.2.0 (9-dic-2026): perfiles de energía, enchufado y con batería.** Lo pidió Bruno («como en
  los portátiles»; Bluetooth y escritorio HDMI encendidos enchufado y apagados con batería, y
  una pantalla que pida el sudo cuando haga falta). `src/model/power_profiles` (puro, con
  pruebas): qué ajustes entran (`profile_keys`: fuera Wi-Fi, Tailscale, `gpu_mem` y las salidas de
  5 V), los de fábrica, `profiles.conf` (aparte de `power.conf`, que la app reescribe entero),
  `profile_changes` y `SourceDebouncer` (15 s quieto; `status` del bq27220: Discharging = batería,
  Charging/Full/Not charging = enchufado). `zeropowerd` mira el enchufe cada 5 s y, con *Auto
  profiles*, pone el perfil al cambiar, al arrancar y al guardar la app: lo suyo en `power.conf`,
  lo del sistema con el ayudante por `sudo -n`. Si pide contraseña, `src/daemon/password_prompt`
  la pide en cuanto la pantalla está encendida: pausa lanzador y app (como el aviso de batería
  baja), coge los teclados con `EVIOCGRAB` (si no puede, no pide nada: lo tecleado acabaría en la
  app de debajo al despertarla), pinta `assets/screens/sudo-<perfil>[-wrong].rgb565`
  (`Tools/generar_pantallas.py`) y los puntos con `FramebufferImage::fill` (la casilla tiene que
  coincidir en los dos). Estado para la app en `$XDG_RUNTIME_DIR/zeropower-profile`. Las teclas a
  caracteres pasan a `src/model/key_chars` (lo usan la app y el servicio). Pantalla `Profiles` en
  el menú (segunda entrada; las tarjetas del menú bajan a 20 px para que quepan cinco). Viene
  apagado (`auto=0`): a quien actualice no le cambia nada. Probado en `plex`: el servicio con
  una batería de mentira (`ZEROPOWERD_BATTERY_DIR`) cambia de perfil en los dos sentidos, y la
  pantalla en el simulador. **Probado en cpzero el mismo día** (sudo sin contraseña; Ethernet en
  Off en los dos perfiles y 1 min de pantalla con batería, como los tenía Bruno): el medidor
  pasa a `Charging` al enchufar y a `Discharging` al quitarlo; tras los 15 s, enchufado tarda
  ~28 s en ponerlo todo y con batería ~35 s (arrancar o parar `lightdm` y el Bluetooth, ~14 s
  cada uno; la CPU cambia lo primero). **Sin probar**: la pantalla de la contraseña (con sudo sin
  contraseña no sale). El aviso «key seen only as an interrupt» del registro no era un teclado
  cogido: `EVIOCGRAB` sobre `event3` funcionaba (sale una vez por arranque).

- **0.1.9 (2-dic-2026): ideas de ZeroOptimize** (sukoshi1507, MIT; código propio). RAM libre
  (`MemAvailable`/`MemTotal`, `power::parse_meminfo`) a la derecha de la línea del interruptor USB
  en *Battery* (textos acortados: en el aparato las letras salen más grandes y se pisaban). Tras
  cada ajuste del sistema que no pide reiniciar, el hilo espera 3 s y la línea de estado añade
  «RAM free +N MB» (`ram_gain_text`, ruido < 5 MB: apagar el Bluetooth marcó -4). `R` dos veces en
  Hardware/Services → `zeropower-helper reset` (= `restore` + `sync_rules`, para que la regla de
  polkit siga si el escritorio queda apagado) con el mismo camino de sudo/contraseña
  (`PowerControl::restore_all`, `run_helper` común con `apply`). *GPU memory* avisa de la cámara
  (ver Hardware). Probado en cpzero: `R R` dejó todo de fábrica («Back to stock · RAM free -58
  MB») y se volvieron a poner a mano los ajustes de Bruno. `Tools/compilar.sh` monta el SDK de
  `.cache` en Docker (en plex el enlace no llevaba a ningún sitio dentro del contenedor).
- **0.1.8 (1-dic-2026): reiniciar y apagar desde Ajustes con el escritorio HDMI apagado.** detonation abrió el issue
  [#4](https://github.com/baltamir1978/ZeroPower/issues/4): con ZeroPower instalada, Ajustes → Sistema → Reiniciar no hace
  nada (por consola sí). El lanzador reinicia con `systemctl reboot -i` (`cp0_lvgl_process.cpp`), y logind, como
  NetworkManager en la 0.1.7, sólo lo deja sin contraseña a una sesión activa: sin LightDM no hay ninguna. La regla de
  polkit (mismo fichero, `50-zeropower-network.rules`, para que `restore` y las versiones viejas la encuentren) da ahora
  también `org.freedesktop.login1.reboot`/`power-off` (con `-multiple-sessions` e `-ignore-inhibit`, por el `-i`) al
  usuario del aparato; el `postinst` (`sync`) la reescribe al actualizar si el escritorio ya estaba apagado. Es la causa
  más probable. **Probado en cpzero** (1-dic): con `getty@tty1` parado (sin sesión activa, como el del issue), con la
  0.1.7 `pkcheck -a org.freedesktop.login1.reboot -p <lanzador>` daba 2 (pide autenticación) y con la 0.1.8, 0; y
  `systemd-run --user systemctl reboot -i` (como el lanzador, sin sesión) reinició el aparato. Luego tty1 vuelve sola.
  Se le pregunta al del issue si tenía el escritorio apagado. `.deb` en `~/Documentos/Software` y release; en la tienda el mismo día (PR #1174, fusionado solo).
- **0.1.7 (28-nov-2026): cambiar de wifi con el escritorio HDMI apagado.** yunbudong11114 contó en la
  discusión #65 (y en [launcher#288](https://github.com/CardputerZero/launcher/issues/288)) que con *HDMI
  desktop* apagado el lanzador no puede pasar a otra wifi guardada («Not authorized to control
  networking»); al encenderlo, sí. El lanzador es un servicio de usuario, fuera de toda sesión: polkit le da
  los permisos de sesión activa sólo si el usuario tiene una sesión gráfica (la de LightDM con autologin).
  Sin LightDM, `network-control` pide autenticación. Arreglo: al apagar el escritorio, el ayudante escribe
  `/etc/polkit-1/rules.d/50-zeropower-network.rules` (acciones `org.freedesktop.NetworkManager.*` para el
  usuario uid 1000); al encenderlo y en `restore` la quita. `zeropower-helper sync` (desde el `postinst`) la
  pone si el escritorio ya estaba apagado. La tienda no deja *empaquetar* reglas de polkit, pero sí que el
  ayudante las escriba (como las de udev). **Probado en cpzero** (28-nov): el `postinst` puso la regla (el escritorio ya
  estaba apagado). En cpzero el fallo no salía porque tiene autologin en tty1
  (`getty@tty1.service.d/autologin.conf`), y esa sesión activa también vale. Con `getty@tty1` parado,
  `pkcheck --action-id org.freedesktop.NetworkManager.network-control --process <pid del lanzador>` da 2
  («requires authentication», como en el issue) sin la regla y 0 con ella. No se cambió de wifi de verdad
  (cortaría el SSH). **Enviada a la tienda: [#1039](https://github.com/CardputerZero/packages/pull/1039).**

- **0.1.6 (27-nov-2026): ver las teclas aunque otra app tenga el teclado.** En la página de la
  tienda (discusión #65 de `CardputerZero/cardputerzero.github.io`, en chino) simonartt contó que con
  la pantalla apagada no la encendía ninguna tecla, por **cardputer-remote** (de RealOuO): su servicio
  se queda el teclado del Cardputer en exclusiva (`EVIOCGRAB`) y reenvía cada tecla por un teclado
  virtual (uinput). ZeroPower sólo miraba el primer teclado (el físico) y no veía nada: además, *Screen
  timeout* (5 min de serie) apagaba la pantalla aunque se estuviera escribiendo.
  - **Todos los teclados** (`scan_keyboards`, cada 5 s, también los que aparecen después, como el
    virtual), con `poll` sobre todos; se apunta cada uno en el registro.
  - **Interrupciones del teclado** como respaldo (`power::irq_count` sobre `/proc/interrupts`; en el
    Cardputer la línea se llama «tca8418c», IRQ 186): si cambian y por evdev no llegó nada, es una tecla.
    Con la pantalla apagada `poll` espera 0,3 s en vez de 1 s.
  - **Probado en cpzero** (27-nov) con un programa que hace lo mismo que cardputer-remote (EVIOCGRAB del
    event3 y reenvío por uinput): ZeroPower ve el teclado virtual y las teclas por interrupción («key seen
    only as an interrupt…», «wake: key», lanzador reanudado).
  - **Lo que no se puede arreglar aquí:** el lanzador (APPLaunch) sólo lee el teclado físico (`/proc/<pid>/fd`
    → event3) y, con la pantalla apagada, deja el framebuffer en negro hasta recibir una tecla. Mientras
    otro tenga el teclado en exclusiva, no la recibe (tampoco las reenviadas por uinput) y la pantalla se
    queda negra aunque ZeroPower la reanude. Se probó a encender la retroiluminación desde ZeroPower: sale
    negra (todo ceros en fb0) y gasta: se quitó. Es cosa del lanzador o de cardputer-remote.
  - Instalada en cpzero. **Enviada a la tienda: [#975](https://github.com/CardputerZero/packages/pull/975)**.
  Contestado en la discusión #65 (chino e inglés): la causa, el apaño y la salvedad del lanzador.

- **0.1.5 (26-nov-2026)**: el PR #2 de Z3R0C1PH3R (contraseña de sudo en pantalla, CPU max
  speed, LED de estado, Grove/GPIO 5V, un interruptor por servicio, Sleep sound card / Pause
  launcher / Saver delay por separado, Desk Mode unplug, lista con barra, textos en inglés) y,
  propio, el **aviso de batería baja**: `zeropowerd` pausa el lanzador y sus hijos, enciende la
  pantalla al 40 % si estaba apagada, copia `assets/screens/low-battery.rgb565` (de
  `Tools/generar_pantallas.py`, RGB565 en crudo) a `/dev/fb0` (`platform::FramebufferImage`) y
  apaga a los 10 s; si entretanto deja de descargar (cargador), devuelve la pantalla y el
  brillo y despierta lo pausado. Para probarlo sin vaciar la batería:
  `ZEROPOWERD_BATTERY_DIR=<carpeta con status y capacity>` (con el servicio parado). Arreglado
  también que volver a 1000 MHz dejaba una línea en blanco de más en `config.txt` (ahora con
  `perl`). **Probado por SSH en cpzero**: CPU max 600/800/1000 (config.txt idéntico al
  volver), LED y 5V con sus reglas de udev, y el aviso con su cancelación (el framebuffer
  tiene la imagen y luego lo de antes). **Apagado real probado** (26-nov-2026, con la batería
  falsa): el aviso se ve los 10 s y luego el aparato se apaga con la pantalla **en negro** (el
  controlador del panel la apaga en el último paso del apagado, en el kernel: el aviso no puede
  quedarse después). Bruno lo da por bueno, y también lo que sólo se ve en la pantalla (lista
  con barra, ayuda, Saver delay). **Enviada a la tienda:
  [#885](https://github.com/CardputerZero/packages/pull/885)** (la 0.1.4, #796, ya está fusionada).
- **0.1.4 (24-nov-2026)**: indicador del interruptor USB en *Battery* (amarillo en Host, verde
  en Slave) y su explicación en la ayuda y el README. Instalada en cpzero y vista en el aparato
  (en Slave). Bruno la da por buena (25-nov-2026: «zero power está ok»). **Enviada a la tienda:
  [#796](https://github.com/CardputerZero/packages/pull/796).**
- **Probada en el aparato (24-nov-2026):** Bruno la da por buena («zeropower ok»). La 0.1.3 está en la tienda ([#675](https://github.com/CardputerZero/packages/pull/675), fusionado).

- **0.1.3 (22-nov-2026) — *Screen timeout*.** El Cardputer se quedó sin batería: a las 16:14
  algo lo despertó y durante una hora el lanzador siguió despierto sin que `zeropowerd` lo
  volviera a pausar (no hay más «screen off» en el registro). Reproducido: si la pantalla se
  enciende **sin tecla** mientras el salvapantallas del lanzador está activo, el lanzador
  sigue en su estado `Locked` creyendo que está a oscuras y **no la vuelve a apagar nunca**
  (su `LockscreenStateModel::poll` no hace nada en `Locked`). Arreglo: `ScreenTimeout`
  (en `power_logic`) apaga la pantalla tras `screen_timeout` s sin teclas (por defecto 300) y
  la tecla siguiente le devuelve el brillo; si otro la enciende, deja de ser nuestra. Además
  `open_app()` ignora hijos zombis (un `nmcli` terminado con el lanzador pausado parecía una
  app abierta) y el registro dice por qué despierta (`wake: key / screen turned on`) y qué app
  hay abierta. Probado en el aparato: pantalla encendida a mano → apagada al minuto; tecla →
  encendida. Instalada en cpzero. **Enviada a la tienda: [#675](https://github.com/CardputerZero/packages/pull/675)**
  (sustituye al #572 de la 0.1.2, cerrado el 22-nov-2026); CI en verde y
  el vídeo de la 0.1.1 enlazado en un comentario; espera revisión de un responsable. Nueva opción «Screen timeout» en Power saving (1/2/5/10 min
  o Never; captura `screenshot/saving.png` rehecha). Límite conocido: la tecla que la
  despierta también le llega al lanzador o a la app. Pendiente (hecho en la 0.1.5): avisar en pantalla antes del
  apagado por batería baja (al «apagar», el CM0 se detiene pero la placa sigue con corriente
  y parece colgado).
- **0.1.2 (20-nov-2026) — lo que pide la tienda.** El primer envío (0.1.1, PR #571) lo rechazó
  la validación de rutas: `/etc/sudoers.d/zeropower` y `usr/lib/systemd/user/zeropowerd.service`.
  Fuera el sudoers (se usa el sudo sin contraseña del usuario) y el servicio pasa a ser de
  sistema con `User=1000`. Reglas: `.github/scripts/install_path_policy.py` de
  `CardputerZero/packages`. Instalada en el aparato (servicio como `bruno`, sudoers fuera).
  **Enviada a la tienda: [#572](https://github.com/CardputerZero/packages/pull/572)**, CI en
  verde, esperando revisión; vídeo en la release `video-0.1.1` (sin ubicación ni audio). #571
  cerrado.

- **0.1.1 (20-nov-2026) — interruptores.** Los ajustes de sí/no son un `lv_switch` al estilo
  de iOS (verde `#34C759`, sin animación), que `ENTER`, `Z` o `C` cambian y aplican al momento
  (lo pidió Bruno: «más fácil un interruptor estilo Apple»). Mientras se aplica ya enseña el
  valor nuevo; si falla, vuelve. Apagar Wi-Fi o Tailscale lo pone ámbar y pide otra pulsación.
  Los de varias opciones siguen con `‹ valor ›` + `ENTER`. Probado en el simulador.

- **0.1.0 (20-nov-2026) — primera versión; instalada en el aparato.**
  - Probada en el simulador (las cuatro pantallas, elegir y aplicar, la confirmación de
    Tailscale/Wi-Fi) y, en el aparato, el ayudante (`status`, `set` por sudo sin contraseña),
    el sudoers (`visudo -c`) y `zeropowerd` (pausa el lanzador con la pantalla apagada; 0,5 %
    de CPU, 3 MB). Con el ayudante se dejaron puestos, a petición de Bruno, **Ethernet
    auto-suspend → off, escritorio HDMI off y Bluetooth off**.
  - Entonces sin probar en el aparato (Bruno lo da todo por bueno el 25-nov-2026): la app en la pantalla del Cardputer, `gpu_mem` (pide
    reiniciar), Wi-Fi/Tailscale desde la app, el apagado por batería baja y `restore` al
    desinstalar.
