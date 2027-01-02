# Changelog

All notable changes to this project are documented in this file.

## [Unreleased]

### Added
- **OnOfre C6 (8 MB)**, the OnOfre C6 image for a C6 module with 8 MB of flash (ESP32-C6-WROOM-1-N8, DevKitC-1 N8): `ESP32C6_8M_RELEASE`, OTA variant `ESP32-C6-ONOFRE-8M`, on the 8 MB C6 layout (two 3.2 MB slots). Same modules and Wi-Fi set-up (app over Bluetooth, or the access point) as the 16 MB image.

## [9.313] - 2026-12-31

### Fixed
- The board's panel showed a door or window sensor the wrong way round: «aberta» with the door closed. The firmware publishes the contact's state ("open" while the magnet holds it shut) and Home Assistant discovery has always read "closed" as an open door; the panel now reads it the same way. MQTT payloads and discovery are unchanged.

### Para testers
- Painel da placa: um sensor de porta ou de janela aparecia ao contrário («aberta» com a porta fechada). Passa a mostrar o mesmo que o Home Assistant. No Home Assistant e por MQTT nada muda.
- As outras imagens só mudam nisto.

## [9.312] - 2026-12-31

### Added
- **OnOfre AC Midea**, a published image for an ESP32-C3 SuperMini on the plug of a Midea-built unit's Wi-Fi module (Junkers, Bosch Climate), through a 5 V level shifter on GPIO20 (RX) and GPIO21 (TX): `ESP32C3_AC_MIDEA_RELEASE`, OTA variant `ESP32-C3-AC-MIDEA`. It was the bench image of 9.311 (`ESP32-C3-AC-TEST`); a board flashed with that one moves to this by a file update.
- OnOfre AC, Midea-built units: a switch on the air conditioner screen to stop the unit beeping on every command. The Samsung bus has no such command that we know of, so those units show no switch.

### Para testers
- Imagem nova no instalador: «OnOfre AC Midea», para um ESP32-C3 SuperMini ligado à ficha do módulo Wi-Fi de um ar condicionado Junkers ou Bosch Climate (placa Midea), com um conversor de nível de 5 V nos GPIO 20 (RX) e 21 (TX). Arranca sozinha nesses pinos, com os comandos ligados. Testada num Junkers real: leitura, comandos e oscilação.
- Quem gravou a imagem de ensaio (aparece como ESP32-C3-AC-TEST em Sistema) passa para esta com «Atualizar por ficheiro», uma vez; daí em diante atualiza sozinha.
- OnOfre AC com Junkers/Bosch: botão «Apito do aparelho» no ecrã do ar condicionado, para o aparelho deixar de apitar a cada comando. Ainda por experimentar num aparelho: digam como corre. Nos Samsung não existe.
- As outras imagens não mudam.

## [9.311] - 2026-12-30

### Added
- Midea-built air conditioners (Junkers, Bosch Climate) in CloudIO and the apps: the unit is a feature of the board like the Samsung ones, with its 17 °C floor and the silent fan speed. Confirmed on a real Junkers.
- Midea: the louver swing (off, vertical, horizontal, both), from the panel, Home Assistant and the cloud. Confirmed on a real Junkers.
- Older Samsung units, one alone on its outdoor unit: the room temperature while it is off. Once it has been off for 15 minutes its own reading is taken, and a sleeping line is woken once an hour to read it. Two units on one outdoor unit still show it only while on.

### Changed
- The board's panel: «Início» is in every menu. A firmware with a screen of its own (air conditioner, inverter, strip, boiler, irrigation, motor) still opens on it, and Início stays beside it with the board's network, signal and time running; on a phone it is on the bar, not under «Mais».

### Fixed
- The air conditioner screen of the board's panel stayed on «Samsung» on a Midea board when the first request for its state failed or came before the settings were read: only a board without Midea answers that way now, and the settings are read before the Wi-Fi.
- OnOfre AC on the AtomS3 Lite: Midea-built splits (Bosch Climate and, as far as the boards show, Junkers) over the plug of their Wi-Fi module, with a 5 V level shifter. Status, and with commands on, power, mode, set temperature, fan, the local panel's air conditioner screen and a Home Assistant climate. Off until configured (`/midea/config`). Not yet run against a real unit, and not in CloudIO yet. docs/MIDEA_UART.md.

### Para testers
- OnOfre AC: ar condicionados Junkers (e outros com placa Midea, como os Bosch Climate) passam a aparecer nas apps e no CloudIO, com ligar, modo, temperatura a partir dos 17 °C, ventoinha com «Silêncio» e oscilação das lâminas. Testado num Junkers real.
- OnOfre AC: nos Samsung mais antigos com uma só unidade interior, a temperatura da divisão aparece também com o aparelho desligado. A placa acorda-o uma vez por hora para a ler.
- Painel da placa: o «Início» está agora em todos os menus, ao lado do ecrã próprio de cada firmware (ar condicionado, inversor, fita, caldeira, rega, motor). A placa continua a abrir no ecrã próprio.
- Painel da placa: uma placa com Junkers já não mostra «Samsung» quando o primeiro pedido falha.
- As outras imagens só mudam no menu do painel.

## [9.310] - 2026-12-30

### Added
- OnOfre AC: Samsung units from before NASA (the older F1/F2 protocol) are recognised by themselves, shown on the panel's «Ar condicionado» screen and driven like the others: on/off, mode, set temperature, fan and swing. `GET /nasa/state` adds `protocol`, `old` and `raw`.
- The older protocol speaks only on the turn the outdoor unit gives. The board registers for it only when there is a command to send, at most every 10 s and three times, then waits 5 minutes; it sends nothing while the outdoor unit reports an error.
- OnOfre AC: a board that nobody configured works on its Grove port by itself, commands included. It sends nothing until somebody asks something of a unit already heard.
- OnOfre AC: swing (still, vertical, horizontal, both) on the panel and in Home Assistant, for NASA and older units.
- OnOfre AC, older units: the outdoor unit's consumption shows as estimated watts (its amperes at 230 V), «Compressor parado» when it draws nothing, and the kWh since the unit was turned on where it counts them.
- OnOfre AC, older units: some minutes after being turned off they stop talking on F1/F2. A command now wakes them up, also when the board restarted meanwhile.

### Changed
- OnOfre AC: commands are always on; the panel's option to switch them off is gone, and a configured board that had them off starts with them on.

### Para testers
- OnOfre AC: já funciona com os ar condicionados Samsung mais antigos. As unidades aparecem sozinhas no ecrã «Ar condicionado»; não é preciso ligar os comandos. O primeiro comando pode demorar até meio minuto.
- OnOfre AC: estes ar condicionados antigos deixam de comunicar uns minutos depois de desligados. É normal; o próximo comando acorda-os.
- OnOfre AC: oscilação das lâminas (vertical e horizontal) no painel da placa e no Home Assistant, também nos Samsung mais recentes. A horizontal só faz efeito nos aparelhos que a têm. Nas apps ainda não aparece.
- OnOfre AC: os comandos passam a estar sempre ligados, sem opção no painel.
- Testado num Samsung de 2015 com uma unidade interior. Com várias unidades interiores, e a oscilação nos mais recentes, ainda não: digam como corre.
- As outras imagens não mudam.

## [9.309] - 2026-12-30

### Fixed
- OnOfre AC (ATOM Lite and AtomS3 Lite): until the Samsung bus was configured, and on every start before the Wi-Fi was up, nothing held the transceiver's input. An auto-direction transceiver can then transmit and hold F1/F2, and the air conditioner's units stop hearing each other. The two Grove lines now have a pull-up from the first instruction, and a configured «idle» pin is held high as soon as the files are read, also with the bus turned off.

### Para testers
- OnOfre AC (ATOM e AtomS3): a placa deixa de poder bloquear a comunicação do ar condicionado enquanto o barramento não está configurado e durante o arranque. Atualiza a placa por USB ou Wi-Fi **antes** de a ligar ao ar condicionado.
- As outras imagens não mudam.

## [9.308] - 2026-12-30

### Added
- Samsung air conditioners: a unit that has said nothing since the board started can be removed from the panel (`POST /nasa/config {"forget":"20.00.05"}`). It also leaves Home Assistant and CloudIO. One still on the bus comes back by itself.

### Fixed
- Samsung air conditioners: the bus address `20.FF.FF` (everyone, or a unit without a number yet) was kept as an indoor unit, «AC 256». It no longer is, and one already stored goes away on the first start.

### Para testers
- Ar condicionado Samsung: a unidade fantasma «AC 256», que ficava sempre «A ler…», desaparece sozinha ao atualizar.
- Ar condicionado Samsung: uma unidade que não deu notícias desde que a placa arrancou passa a ter «Remover» no painel da placa. Sai também do Home Assistant e do CloudIO; se ainda estiver ligada, volta a aparecer sozinha.
- As outras imagens não mudam.

## [9.307] - 2026-12-30

### Fixed
- ESP32 family: an update whose connection to the server never opens («HTTP error: connection refused», seen on an ESP32 reading a Deye inverter) is tried once more right after the restart, before the panel, MQTT and the sensors take the memory. As the ESP8266 already did. The boiler and the gate motor keep running meanwhile.
- The device log now says the free memory, the largest block and the TLS error when that happens.

### Para testers
- Placas ESP32 (todas as imagens): se a atualização falhar por a placa não conseguir ligar-se ao servidor («connection refused»), ela reinicia e tenta mais uma vez sozinha, logo no arranque. Não é preciso desligar a corrente. Portões, caldeira e relés continuam a funcionar enquanto isso.
- Atenção: a atualização para a 9.307 ainda é feita pela versão que a placa tem. Quem já tinha esse erro pode ter de instalar esta por ficheiro; a ajuda conta a partir da seguinte.
- Se voltar a falhar, mandem o registo da placa: passa a dizer a memória livre e o erro exato.

## [9.306] - 2026-12-29

### Fixed
- OnOfre AC on the M5Stack AtomS3 Lite (`ESP32-S3-ATOM-AC`): the board reset in a loop about a second after power-up and never brought its access point up. The boot-time I2C scan used GPIO32/33, the classic ESP32's default bus; on the ESP32-S3 those are SPI flash lines. On this chip the default pins are now the board's bottom header (I2C on 38/39).

### Para testers
- OnOfre AC no AtomS3 Lite: a 9.305 não arrancava (reiniciava em ciclo e nunca aparecia a rede Wi-Fi da placa). Instalar de novo por USB em bhonofre.pt/flash, escolhendo a 9.306, e dizer se a rede da placa aparece e se o painel abre.
- As outras imagens não mudam.

## [9.305] - 2026-12-29

### Added
- OnOfre AC for the M5Stack AtomS3 Lite (`ESP32S3_ATOM_AC_RELEASE`, OTA variant `ESP32-S3-ATOM-AC`): the Samsung air conditioner image on the ESP32-S3 with 8 MB. With the ATOM Tail485 on the Grove port: `rx` 1, `idle` 2. Not yet run on a board.

### Changed
- Samsung NASA bus documentation now describes reading and control on the OnOfre Bridge and the OnOfre AC image: power, mode, set temperature (16–30 °C) and fan per indoor unit, once `control` is on. Commands stay off until then. On the Bridge, UART1 is shared with the LD2420 / LD2412, TOFSense and SEN0676 drivers still in that image.

### Para testers
- OnOfre AC num M5Stack AtomS3 Lite com ATOM Tail485: instalar por USB em bhonofre.pt/flash (imagem «OnOfre AC (AtomS3 Lite)»). No painel da placa, o barramento Samsung usa `rx` 1 e `idle` 2. Esta imagem ainda não correu numa placa: foi feita a partir do esquema de pinos. Digam se arranca, se liga ao Wi-Fi e se lê as unidades interiores.
- As outras imagens não mudam.

## [9.304] - 2026-12-27

### Added
- Samsung air conditioners in CloudIO: while commands are on, each indoor unit is a `CLIMATE` / `SAMSUNG_AC` feature (`<chip>ac<channel><address>`). State as JSON on `<user>/<chip>/climate/<id>/status` (`mode`, `last`, `fan`, `target`, `current`, and `systemPower`, the W the whole system draws), commands on `.../set` (`mode`, `temperature`, `fan`; plain on/off from older apps also work). A change goes at once, the room's temperature and the power at most once a minute. Needs the CloudIO side first.
- `/nasa.json` keeps the indoor units already heard, so the cloud sync lists them right after a restart: CloudIO drops the features a board no longer lists.
- Mode `on`: back on in the mode the unit was left in.

### Para testers
- No Atom ligado ao F1/F2, com os comandos ligados: cada unidade interior passa a aparecer na conta como «Ar condicionado». Mudem o modo, a temperatura e a ventoinha na app e confirmem na unidade; reiniciem a placa e vejam que os nomes e as divisões se mantêm.

## [9.303] - 2026-12-26

### Fixed
- OnOfre Bridge (ESP32-C6-DEYE-8M): Wi-Fi modem sleep is on again. Since 9.278, when this image gained the access point, it was turned off; Wi-Fi and Bluetooth share the C6's one radio, and about half of the connections to the Deye logger timed out («sem ligação ao logger»), with a 60 s wait after each. Every image that reads over Bluetooth (`DEYE_BLE_SUPPORT`) now keeps modem sleep on; the others are unchanged.

### Para testers
- OnOfre Bridge com inversor Deye por Bluetooth: as leituras devem voltar a chegar de 30 em 30 segundos, sem os buracos de 1 a 2 minutos. No registo do painel local, «sem ligação ao logger» deve passar a ser raro.
- As outras imagens não mudam.

## [9.302] - 2026-12-25

### Added
- Deye inverters (1P and 3P, over Wi-Fi and Bluetooth): the GEN port. Energy today and in total, power, voltage (per phase on the 3P) and the port's relay, in the MQTT message (`detail.today[6]`, `detail.total[6]`, `detail.genW`, `detail.genV`, `detail.genP`, `genRelay`), in Home Assistant and on the local panel's «Inversor» screen. Based on a community contribution.
- Only an inverter that uses the port gets any of it: one whose GEN counters are zero and whose GEN relay is open publishes the same message, the same Home Assistant entities and reads the same number of registers as before. The port's own registers (3P 0x0295..0x029B; 1P 62 and 195) are an extra, optional read made only while the port is in use; if it keeps failing it is retried once every 60 polls.
- `/config` on the ESP32: `featStack` (bytes of the features task's stack never used) and `sseDropped` (panel events not delivered since boot).

### Changed
- ESP32: the panel's live events are queued and sent from the main loop instead of from the features task, with the newest state per function kept when several wait. Sending them from two tasks could restart the board (Panic) with the panel open.
- ESP32: the features task's stack goes from 4048 to 8192 bytes.
- Deye 1P register map: block 90..97 became 90..92 and 95..97, and 167..193 became 166..193 (same number of requests).

### Para testers
- Inversores Deye com alguma coisa ligada à porta GEN (gerador, carga inteligente ou microinversores): no painel local, ecrã «Inversor», aparece o cartão «Porta GEN» com tensão, potência e o estado do relé, e a linha «Porta GEN» nos contadores de hoje e de sempre. No Home Assistant aparecem as entidades «Gen …». Digam se os valores batem com os do ecrã do inversor ou da app da Deye, sobretudo nos monofásicos, que não foram testados em bancada.
- Inversores Deye sem nada na porta GEN: não deve mudar nada, nem no painel nem no Home Assistant.
- Quem tinha a placa a reiniciar com o painel local aberto: digam se deixou de acontecer.

## [9.301] - 2026-12-24

### Added
- Water meter (LDC1612, ESP32 boards): guided calibration. The board measures the signal with all water shut and then with a tap open over five turns, and from then on uses a threshold made for that installation instead of the built-in ceiling of 600 counts. A measurement whose signal is under three times the noise is reported and not stored.
- `POST /water/calibrate {"id","action"}` with `status`, `start`, `save`, `cancel` and `clear`.
- Local panel: «Calibração» in the water meter's editor, with the steps and the result.

### Changed
- Water meter: while a calibration says the water is shut, nothing is counted. A meter that was never calibrated counts exactly as before.

### Para testers
- Contador de água: em Funções › Contador de água › «Calibração», carregar em «Calibrar», fechar toda a água, confirmar, e depois abrir uma torneira até contar 5 voltas. Guardar se o sinal for bom ou fraco. Com «Sinal insuficiente» nada é guardado: aproximar o sensor da roda e repetir.
- Depois de calibrar, com a água toda fechada o total não deve subir.
- «Apagar calibração» volta à sensibilidade de origem.

## [9.300] - 2026-12-24

### Added
- Samsung air conditioners (`ESP32-ATOM-AC`): commands on the F1/F2 bus, off until `control` is turned on in `/nasa/config`. Power, mode, target temperature (16–30 °C) and fan per indoor unit, each confirmed by the unit's ack.
- Home Assistant: one `climate` entity per indoor unit over MQTT (`onofre/<chip>/ac/<address>/…`).
- `POST /nasa/command {"unit","mode","temperature","fan"}`; `/nasa/state` adds `control`, the command counters, the units' `climate` and the `outdoor` meter (`power` W, `energy` Wh, whole system).
- Each indoor unit can be named, in the panel or with `POST /nasa/config {"name":{"unit","text"}}`; Home Assistant takes the same name.
- Local panel: «Ar condicionado» screen (flavor `ac`), shown while commands are on.

### Fixed
- The bus listener refused to start after a software reset (OTA) with «UART1 ocupada» on the classic ESP32.
- A firmware upload from the local panel no longer drops after 3 s without data, which a weak Wi-Fi signal reaches mid-file (now 30 s).

### Para testers
- No Atom ligado ao F1/F2, com os comandos ligados: abram o painel local, ecrã «Ar condicionado». Cada interior mostra a temperatura da divisão e a definida, e pode mudar de nome no lápis. Liguem uma unidade, mudem o modo, a ventoinha e a temperatura, e confirmem na máquina.

## [9.299] - 2026-12-23

### Fixed
- Local panel: on boards whose screen is a flavor (Fita LED, Caldeira, Clima, Rega, Inversor, Motor) the «versão disponível» notice never showed, because it only existed in Início and in Sistema. The flavor headers now carry the same chip, and a lime dot marks «Sistema» in the menu (and «Mais», when Sistema is inside it).

### Para testers
- Numa placa com flavor (fita LED, caldeira, rega, inversor ou motor) e firmware anterior ao publicado: abram o painel local. No ecrã do flavor deve aparecer «9.x disponível» e um ponto lima em «Sistema». Tocar no aviso abre «Sistema», onde se instala. Depois de atualizar, o aviso e o ponto desaparecem.

## [9.298] - 2026-12-22

### Added
- Level meters (TOFSense, SEN0676): each sensor is a «Tanque» or a «Distância» (`levelMode`: `TANK` / `DISTANCE`). A tank shows its fill in % once both tank distances are set; a distance shows only the cm. `level` in the state and the Home Assistant «<nome> nivel» entity are there only for a calibrated tank; a distance keeps its calibration stored but unused. A configuration saved before this version gets `TANK` when it is calibrated, `DISTANCE` otherwise. Local panel: «Tipo de sensor» in the sensor settings, the tank distances only for «Tanque», and the card shows the % big with the cm small for a tank, only the cm for a distance.
- The cloud sync and the backup now send `levelMode`, `levelEmptyCm` and `levelFullCm`, so CloudIO and the apps know the type and the calibration (brunohorta82/cloudio#226).
- New cloud command `LEVEL_CONFIG:<uniqueId>:<TANK|DISTANCE>:<emptyCm>:<fullCm>` (cm, up to one decimal kept, 0 = unset), sent by the apps (iOS 2.4.9, Android onofre_android#114): the board checks it, saves it, refreshes Home Assistant and syncs the cloud again. Images without level meters ignore it.

### Fixed
- ESP32-C6: two boards could get the same device id. The id (chipId: the board's name in CloudIO, the MQTT topics, Home Assistant, the apps and the Bluetooth name `ONOFRE<id>`) is the low 24 bits of the MAC, but on the C6 the core hands over the 8-byte EUI-64 (`MAC[0..2] FF FE MAC[3..5]`), so every C6 got `16776704 + MAC[3]` — only 256 possible ids (16776704–16776959). Two real boards already shared 16776783. Boards already in use keep their id: on the first boot with this version, a board with a stored configuration keeps the id it had. Only a board that was never set up (no configuration) takes the id from the real 6-byte MAC, as the classic ESP32 always did (e.g. A0:F2:62:4F:4E:74 → 5197428). The id chosen is kept in NVS (namespace `onofre_id`), which survives updates and a reset to defaults: the reset and a failed Wi-Fi provisioning erase NVS and now write the id back. Only an erase of the whole flash (cable) gives a board a new id. Chips whose id was not in that range (classic ESP32, C3) and the ESP8266 are not changed at all.

### Para testers
- Sensor de nível (TOFSense ou SEN0676): na app (iOS ou Android) ou no painel local, escolham «Tipo de sensor» › «Tanque» e indiquem as distâncias com o tanque vazio e cheio: o cartão passa a mostrar a percentagem grande e os cm pequenos, e o Home Assistant ganha a entidade de nível. Mudem para «Distância»: fica só a distância em cm e a percentagem desaparece. Um sensor que já tinha as distâncias configuradas antes desta versão deve aparecer como «Tanque».
- Placa C6 já em uso: atualizem e confirmem que o dispositivo continua com o mesmo id (na app, no painel da CloudIO e no Home Assistant não aparece nenhum dispositivo novo). Façam um repor de fábrica: depois de reconfigurada, a placa deve voltar com o mesmo id.
- Placa C6 nova (ou apagada por cabo): o id deixa de ficar entre 16776704 e 16776959 e passa a ser os últimos 3 bytes do MAC em decimal (ex.: MAC …:4F:4E:74 → 5197428). O nome Bluetooth é `ONOFRE<id>`.

## [9.297] - 2026-12-22

### Added
- Sensor driver for the DFRobot SEN0676, an 80 GHz radar level meter (0.15–40 m, ±5 mm) on a 3.3 V UART speaking Modbus RTU (115200 8N1, address 1). The driver asks for the distance register (0x0001) once a second without blocking (reply timeout 250 ms), checks address, function, byte count and CRC, and publishes `distance` in centimetres with one decimal: the same key and unit as the TOFSense, so CloudIO and the apps read both the same way. Values outside the range (65535 = no value) are left out. After 5 s without answers the device log says «sen0676: sem respostas (rx/tx trocados?)». Driver text to the cloud: `SEN0676` (CloudIO maps it to DISTANCE, brunohorta82/cloudio#225). Family LEVEL_METER, two pins (RX, TX) chosen in the local panel, Home Assistant distance entity. It ships in the same images as the TOFSense (part of the «tofsense» module; `-D NO_SEN0676` leaves it out). Not yet read from a real sensor with this driver.
- Tank percentage on the level meters (TOFSense and SEN0676, ESP32 images): two new fields in the feature editor, «Distância com o tanque vazio» and «Distância com o tanque cheio» (`levelEmptyCm`, `levelFullCm`, cm from the sensor to the surface). With both set (above 0, up to 5000 cm, at least 1 cm apart) every reading also carries `level`, 0–100 % (clamped, one decimal), shown on the panel card («45% · 110 cm») and announced to Home Assistant as «<nome> nivel» in %. Blank clears a field and takes the percentage away. The two distances are stored with the feature and kept in backups; they are not sent in the cloud sync. CloudIO ignores the extra `level` key for now (history and the cards keep using `distance`).
- ESP32-C6: GPIO16 and GPIO17 (UART0 TX/RX) can now be chosen in the panel. Every C6 image has its console on the native USB, so the pair is free — e.g. for the SEN0676's UART. The ROM boot banner still toggles GPIO16 for a moment at every reset, so prefer it for a sensor rather than a relay. Unit C6L and EasyHAN B5 keep their own pin lists.
- Bench env `ESP32C6_SEN0676_DEBUG` (4 MB C6 DevKitC-1): creates the sensor on GPIO17 (RX) / GPIO16 (TX) by itself and runs it without Wi-Fi. Not a release image.

### Fixed
- Local panel, Nova função › TOFSense: creating it failed with «tipo inválido». The firmware accepted the driver and checked both pins but never built the feature (the second switch of `prepareNewFeature()` had no TOFSense case). It is now created with the name and the RX/TX pins chosen in the panel.

### Para testers
- Sensor de nível por radar (SEN0676): no painel local, Nova função › Sensores › «Nível por radar (SEN0676)», escolham o PINO RX (onde liga o TX do sensor) e o PINO TX (onde liga o RX do sensor). Numa placa C6 já podem escolher o GPIO17 (RX) e o GPIO16 (TX). O sensor alimenta-se a 3,5–5 V. A função deve mostrar a distância em cm, atualizada de segundo em segundo. Se aparecer «sem respostas (rx/tx trocados?)» no registo, troquem os dois pinos. Atenção: o driver ainda não foi testado com o sensor real.
- Percentagem do tanque: em Funções, abram o sensor de nível (SEN0676 ou TOFSense) e preencham a distância com o tanque vazio e com o tanque cheio (em cm, do sensor até à água). Gravem: o cartão deve passar a mostrar «NN% · NNN cm», e o Home Assistant ganha a entidade «<nome> nivel» em %. Apaguem um dos campos e gravem: volta a mostrar só a distância.
- TOFSense: Nova função › «Distância laser (TOFSense)» deve criar a função (antes dava «tipo inválido»).

## [9.296] - 2026-12-21

### Added
- Cloud sync: the device now sends its uptime (seconds since boot, from the 64-bit timers so it does not wrap after 49.7 days). CloudIO keeps the boot moment, and the apps show «Ligado há…» from the boot instead of from the last cloud connection, so a Wi-Fi drop no longer looks like a restart.

### Para testers
- Depois de atualizar, abram o dispositivo na app (ou no painel da CloudIO): deve dizer «Ligado há…» desde o último arranque, com o motivo (falta de energia, reinício pedido, erro). Se o Wi-Fi cair sem a placa reiniciar, o «Ligado há» continua a contar e aparece «na cloud há…».

## [9.295] - 2026-12-21

### Fixed
- Local panel, restart / factory reset screen («A reiniciar…»): a large black shape covered the middle of the progress ring. The ring's rule (`.pr svg`: absolute, full size, rotated) also caught the power icon inside, which had no styles of its own. The rule now targets only the ring's svg (`.pr>svg`) and the icon sits in its own round badge.

### Para testers
- Painel local: em Sistema, carreguem em Reiniciar. No ecrã «A reiniciar…» o anel deve ter um ícone verde de ligar ao centro, sem o disco preto que aparecia antes.

## [9.294] - 2026-12-21

### Fixed
- Local panel on a phone, water meter editor: the hint under the fields broke into narrow columns, because `.note` is a flex box and every `<b>` in a plain-text hint became its own column. Plain `<p class="note">` hints in the editor are now blocks; notes with an icon are unchanged. The m³ / litres pair aligns its inputs to the bottom, so the longer litres label wrapping no longer pushes its field down.

### Para testers
- Contador de água, no painel local pelo telemóvel: abram Funções › Contador de água. A explicação por baixo dos campos deve ler-se como texto normal (antes partia-se em colunas estreitas), e os campos dos m³ e dos litros devem ficar à mesma altura.

## [9.293] - 2026-12-21

### Fixed
- I2C discovery at boot («Smart Bus»): a sensor that comes up holding the bus after a power cut no longer keeps the board off the network. The scan probed all 126 addresses with the core's long timeout (about 0.8 s each on the ESP32), so a cold boot could sit there for one and a half to two minutes before the Wi-Fi started, and the board looked dead (no ping, no panel, no adoption) until it was reset. The bus is now freed first (nine SCL pulses and a STOP when SDA or SCL is low), each probe waits at most 20 ms on the ESP32, and the scan stops after three bus errors in a row. On the ESP8266 static RAM is unchanged.

### Para testers
- Placas com sensores I2C (luz, temperatura/humidade, ecrã): depois de uma falha de luz, a placa podia ficar um a dois minutos sem Wi-Fi a procurar os sensores, e parecia morta (sem painel, sem adoção). Agora liga-se ao Wi-Fi em poucos segundos. Para testar: com os sensores ligados, desliguem a placa da corrente, voltem a ligar, e confirmem que o painel abre em menos de 15 s e que os sensores continuam a aparecer.

## [9.292] - 2026-12-21

### Added
- New image **OnOfre AC** (`ESP32_ATOM_AC_RELEASE`, OTA variant `ESP32-ATOM-AC`) for an M5Stack ATOM Lite (ESP32-PICO-D4, 4 MB) on an ATOM Tail485: the base and the Samsung NASA bus listener only (no relays, KNX, sensors, energy, strip or boiler), same layout as `ESP32_4M`. Listener pins on this pair: rx GPIO32, idle GPIO26. The listener's UART checks now also work on the classic ESP32's core 2.x, where they read the GPIO matrix (UART1 TX routed to a pin, RX taken from one) instead of the core's pin record. Image 1,355,281 B of a 1,835,008 B slot; static RAM 66,476 B.

### Fixed
- Deye (Solarman logger): a single lost or damaged reply no longer throws the whole poll away. Each register block is retried up to 3 times, 300 ms apart, when the reply is late, empty («inversor não respondeu ao logger») or damaged (checksum/CRC); blocks already read are kept. A Modbus exception, a wrong serial, a connection closed by the logger and a send failure are not retried. Retries stop once the poll has run 15 s, so a dead logger cannot hold the worker. The TCP connection is tried twice (500 ms apart) before «logger inacessível», and after a failed poll the next one comes in 5 s instead of the full interval, for the first 3 failures in a row only. This stops the red «Sem resposta do inversor» banner that kept appearing on a busy logger. Reported with the patch by a tester.
- Wi-Fi setup (access point, app and captive form): it offered every template, also on images that cannot build it. The board joined the home network, refused the template and rolled the whole setup back, so the app ended in «Algo correu mal». Setup now offers only the templates whose modules are in the image, and an image that can build none (OnOfre AC: base and the Samsung bus listener) does not ask for one (`setupAsksTemplate()`).

### Para testers
- Deye (logger Solarman): a leitura aguenta melhor um logger lento ou ocupado. Uma resposta perdida já não deita fora o ciclo inteiro: repete-se o bloco até 3 vezes, e depois de uma falha a leitura seguinte vem ao fim de 5 s (só nas 3 primeiras falhas seguidas). Deve deixar de aparecer o aviso vermelho «Sem resposta do inversor» sem razão. Se aparecer, o estado da ponte mostra a falha seguida («falhas seguidas»).

## [9.291] - 2026-12-19

### Added
- OnOfre Bridge: Samsung air conditioner bus (F1/F2, NASA protocol) listener, off until configured. It only reads, through an RS485 transceiver (no TX pin, no writes; an optional pin held high keeps an auto-direction transceiver in receive), and shows the units, their latest message values and the last packets at `/nasa/state`. First step to confirm the protocol on the house's AR60F units before any control is built. See docs/SAMSUNG_NASA_BUS.md.

### Para testers
- OnOfre Bridge: nada muda para quem já o tem. A escuta do barramento dos ar condicionados Samsung vem desligada. Para testar (só quem tiver um AC Samsung e um transceptor RS485): com o disjuntor do AC desligado, ligar o A ao F1 e o B ao F2 de uma unidade interior, a saída RX do transceptor a um GPIO livre do Bridge e a entrada TX a outro; depois ativar com POST /nasa/config {"enabled":true,"rx":<pino>,"idle":<pino>} e abrir /nasa/state. Devem aparecer unidades, pacotes a contar e quase nenhum erro de crc; ao mudar o comando, os valores 0x4000 (ligado), 0x4001 (modo) e 0x4201 (temperatura pretendida) devem mudar. A placa nunca envia nada para o barramento.

## [9.290] - 2026-12-18

### Fixed
- Home Assistant (HAN): the «Contract» sensor was announced as `device_class: power` in kVA, which Home Assistant rejects ("The unit of measurement kVA is not valid together with device class power"), so the entity was never created. It is now announced as `apparent_power`, which takes kVA; value and unit are unchanged. On the ESP8266 HAN the discovery literals moved to flash, so static RAM does not grow.

### Para testers
- Leitor HAN com Home Assistant: o sensor «Contract» (potência contratada, em kVA) passa a aparecer no Home Assistant. Antes o Home Assistant recusava-o com «The unit of measurement kVA is not valid together with device class power» e a entidade não era criada. Para testar: depois de atualizar, com o MQTT ligado, confirmem que o dispositivo da HAN no Home Assistant mostra «Contract» com o valor do contrato em kVA e que o erro deixou de aparecer nos registos.

## [9.289] - 2026-12-18

### Fixed
- Setup portal (ESP32): «Procurar redes» still came back empty. With the setup AP up a full sweep takes longer than the 6 s the ESP32 core allows (20 x 300 ms per channel), so the core reported WIFI_SCAN_FAILED while the driver was still sweeping; the retries then failed at once and the page was told there was nothing, while the first sweep finished a moment later with the networks. The portal now waits up to 15 s for that sweep, and a sweep started with the AP that nobody has read yet is used instead of being thrown away. An optional `PORTAL_SCAN_TRACE` build flag prints the scan steps on the serial port.

### Para testers
- Portal de configuração numa placa ESP32 (a rede «OnOfre-…» de uma placa por configurar): «Procurar redes» volta a mostrar as redes. Antes a lista podia vir vazia com «Nenhuma rede encontrada», mesmo com redes por perto. Na primeira vez que abres a lista as redes devem aparecer logo; «Procurar de novo» pode demorar uns segundos.

## [9.288] - 2026-12-17

### Fixed
- Inversor Deye, local panel: «N falhas seguidas» counted every failed poll since boot, so an inverter read 31 s ago could say «66 falhas seguidas». The state now carries `failStreak` (failures in a row, 0 after a good reading) and the panel says that; one or two missed polls after a good reading show «A tentar outra vez» in amber, not the red «Sem resposta do inversor».

### Para testers
- Inversor Deye, no painel da placa: o aviso «N falhas seguidas» contava todas as falhas desde que a placa arrancou, por isso podia dizer «66 falhas seguidas» com uma leitura boa de há 31 segundos. Agora conta só as falhas de seguida e volta a zero quando o inversor responde. Uma ou duas leituras falhadas depois de uma boa passam a mostrar «A tentar outra vez» a amarelo; o aviso vermelho «Sem resposta do inversor» só aparece à terceira falha seguida. Para testar: com o inversor a funcionar, o ecrã deve ficar em «Normal»; se desligarem o logger, deve passar a amarelo e, ao fim de três tentativas, a vermelho.

## [9.287] - 2026-12-17

### Fixed
- Setup portal: «Procurar redes» sometimes found nothing. An empty or failed sweep (JustWifi taking the results, or a sweep failing while the soft AP is busy) was reported at once as an empty list, and the page gave up after 18 s. The firmware now sweeps twice more before saying there is nothing, and the page waits up to 45 s.
- Panel and setup portal: a field filled by the browser's autofill (the MQTT user and password, the Wi-Fi password) showed the browser's pale background with the theme's white text, so what was typed could not be seen. The fields keep their own colours.

### Para testers
- Portal de configuração (a rede «OnOfre-…» de uma placa por configurar): «Procurar redes» encontra as redes mais vezes. Antes, quando uma pesquisa vinha vazia ou falhava, a página dizia logo que não havia redes; agora a placa repete a pesquisa até duas vezes e a página espera até 45 segundos. Para testar: numa placa por configurar, liguem-se à rede dela e carreguem em procurar redes várias vezes seguidas.
- Painel da placa e portal: os campos preenchidos pelo telemóvel ou pelo browser (o utilizador e a palavra-passe do MQTT, a palavra-passe do Wi-Fi) voltam a mostrar o que lá está escrito. Antes o browser pintava o campo de claro e o texto branco deixava de se ver. Para testar: com o utilizador e a palavra-passe do MQTT guardados no telemóvel, abram o ecrã MQTT e confirmem que se lê o que foi preenchido.

## [9.286] - 2026-12-17

### Fixed
- Panel: the glow around the two Início rings was cut into a square by the SVG box (the ring leaves 4 units of margin and the glow needs more). It now spills past the box and stays round.

### Para testers
- Corrigido no painel da placa: o brilho à volta dos dois mostradores do Início (sinal e memória livre) aparecia cortado em quadrado, com os lados direitos. Agora fica redondo. É só o aspeto; não muda nada no que a placa faz. Para testar: abram o painel da placa no telemóvel e no computador e confirmem que o brilho verde dos dois círculos não tem cantos.

## [9.285] - 2026-12-17

### Fixed
- Local panel: a board with a flavor screen (the Deye inverter, the irrigation valves) and other accessories keeps Início in the menu, beside the flavor. The flavor screen used to take Início's place, so a gate board that also read an inverter had no «Abrir / fechar» button anywhere. Início has its own address (`#/inicio`) there; `#/` still opens the flavor. A board with nothing but the flavor's own equipment is unchanged.

### Para testers
- Corrigido no painel da placa: uma placa com um ecrã próprio (o Inversor Deye ou a Rega) e também relés, estores ou um portão volta a ter o «Início» no menu, ao lado desse ecrã. Antes o ecrã do inversor tomava o lugar do Início, e num portão que também lia um inversor o botão «Abrir / fechar» desaparecia. A placa continua a abrir no ecrã do inversor; o portão e os outros acessórios estão em «Início». Uma placa só com o inversor (a Bridge) fica igual. Para testar: numa placa com um portão ou relé e um inversor Deye configurado, confirmem que o menu mostra «Inversor» e «Início» e que o botão do portão está no Início.

## [9.284] - 2026-12-17

### Fixed
- Local panel on a phone (a Galaxy S24 reports 360 CSS px): on the MQTT screen the server address and the password were cut off in their fields, and the server in the «Estado» card broke in the middle of its name because its `.w` (wide cell) class had no rule. The address, port, user and password now take a row each on a narrow screen, and the server takes the whole row. On the Funções screen the «Adicionar» button goes under the text instead of squeezing it, and the Sistema title breaks in balanced lines («OnOfre 32 / (8 MB)»).

### Para testers
- Corrigido no painel da placa, no telemóvel (testado a 360 px, a largura de um Samsung S24): no ecrã MQTT o endereço do servidor e a palavra-passe apareciam cortados nos campos e o servidor partia-se a meio do nome no cartão «Estado»; agora cada campo (endereço, porta, utilizador, palavra-passe) ocupa uma linha e o servidor aparece inteiro. Na página Funções o botão «Adicionar» passa para baixo do texto em vez de o espremer, e o título do ecrã Sistema («OnOfre 32 (8 MB)») já não se parte dentro do «(8 MB)». Não muda nada no que a placa faz nem na configuração. Se ainda virem algo mal no telemóvel, mandem uma captura do ecrã e o modelo do telemóvel.

## [9.283] - 2026-12-17

### Fixed
- Panel on a phone narrower than about 375 px: the second ring of the Início card («KB livres») and the end of the «Ligado há» line were cut off at the card's right edge. The rings are fixed at 150 px, and two of them plus the gap need 314 px, which the card does not have on a small phone, so the card grew and clipped them. They now shrink with the card.

### Para testers
- Corrigido no painel da placa, no telemóvel: nos ecrãs estreitos (menos de uns 375 px de largura) o segundo mostrador do cartão do Início («KB livres») saía do cartão e ficava cortado, e o fim da linha «Ligado há…» também. Os dois mostradores passam a encolher com o cartão e cabem em qualquer largura. Não muda nada no que a placa faz nem na configuração; é só o aspeto do painel no telemóvel. Se ainda vires algo cortado, mandem uma captura de ecrã com o modelo do telemóvel.

## [9.282] - 2026-12-16

### Added
- New image `ESP32C3_ONOFRE_RELEASE` for a XIAO ESP32-C3 (4 MB), variant `ESP32-C3-ONOFRE`, panel label **OnOfre C3**: the same functions as the OnOfre 32 (4 MB) on a C3, which could not take that image (another architecture). Relays and buttons, KNX, the board's access point for the Wi-Fi, every sensor, the water meter, the garden valves as plain relays, the LED strip and the boiler logic without its panel screens. No PZEM, OLED or Deye. The plain `ESP32-C3` variant stays the OnOfre LED image.

### Fixed
- The full-flash step of the release workflow now takes the esptool that has `merge_bin`. The cache can hold an older one, and the 9.281 ESP32-4M build failed on it.

### Para testers
- Nova imagem **OnOfre C3**, para a XIAO ESP32-C3 (4 MB) e placas C3 equivalentes. A atualização é `ESP32-C3-ONOFRE`, diferente da OnOfre LED do C3 (`ESP32-C3`). Traz as mesmas funções da OnOfre 32 (4 MB): relés e botões, KNX, o Wi-Fi configurado pelo ponto de acesso da própria placa, todos os sensores (básicos, SHT4x, LTR303, radares LD2420, LD2412 e LD2410, TMF882x, contador de água e TOFSense), as válvulas de rega como relés simples, a fita LED e a lógica da caldeira sem os ecrãs. Não traz PZEM, ecrã OLED nem Deye. A imagem ocupa quase todo o espaço da placa (sobram 57 KB no slot), por isso avisem se alguma função faltar ou der problemas de memória.
- Uma placa C3 que já esteja a correr a OnOfre LED (por exemplo com radares) **não** muda sozinha para esta imagem: a atualização automática mantém-na na OnOfre LED. Para ter os sensores, grava-se uma vez a OnOfre C3 pelo Dr Onofre (instalar firmware) ou pelo painel, e a configuração fica.
- Corrigido do lado da publicação: a compilação da OnOfre 32 (4 MB) falhou na 9.281 e teve de ser repetida; não afeta o que está nas placas.

## [9.281] - 2026-12-16

### Fixed
- The «Inversor Deye» screen no longer replaces Início on the OnOfre 32 (8 MB) and the OnOfre C6. Those images carry the Bluetooth inverter reader, and the firmware listed the Deye screen whenever the reader was built in, so every device on them (a garage gate, a PZEM board) opened on an empty «Inversor Deye, por configurar» page with no way to its accessories. The screen now shows from the first boot only on the Deye bridge builds (`DEYE_BRIDGE_BUILD`); on the other images it shows once an inverter is set up, like the LED strip and the boiler.

### Para testers
- Corrigido: na OnOfre 32 (8 MB) e na OnOfre C6, o painel local abria num ecrã «Inversor Deye, por configurar» no lugar do Início, mesmo sem inversor nenhum, e por isso não havia cartões para controlar um portão, uma placa PZEM ou os relés. O Início volta a ser a página inicial. O ecrã do inversor só aparece quando houver um inversor configurado; na OnOfre Bridge continua a aparecer logo desde o primeiro arranque. Não é preciso mexer na configuração: o que estava gravado fica.

## [9.280] - 2026-12-16

### Added
- New image `ESP32_PICO_8M_PZEM_RELEASE` for an ESP32-PICO with 8 MB of in-package flash (ESP32-PICO-V3-02, PICO-MINI-02), variant `ESP32-PICO-8M-PZEM`, panel label **OnOfre PZEM PICO**. The same functions as the ESP8266 OnOfre PZEM: relays and buttons, KNX, the PZEM v1 and v3 and the OLED; nothing else. It finds the PZEM v3 (Modbus addresses) and the OLED (I2C) by itself at boot (`PZEM_DISCOVERY`).

### Fixed
- The irrigation scheduler is only in the OnOfre Rega image again. The generic OnOfre 32 (8 MB) and the OnOfre C6 carried it in 9.279, so every device on them (a garage gate, a PZEM board) showed an empty «Rega» screen in the local panel. A stored program is kept in the configuration and does not run.

### Para testers
- A rega programada só vem agora na OnOfre Garden. A OnOfre 32 (8 MB) e a OnOfre C6 deixam de a trazer, e com isso o ecrã «Rega» vazio («Ainda não há zonas de rega») deixa de aparecer num portão de garagem ou numa placa PZEM. Um programa de rega que já estivesse gravado mantém-se na configuração, sem correr. As válvulas ficam como relés simples. Se usas rega a sério, a imagem certa é a OnOfre Garden (C6 de 16 MB).
- Nova imagem OnOfre PZEM PICO, para um ESP32-PICO com 8 MB (PICO-V3-02, PICO-MINI-02). A atualização é `ESP32-PICO-8M-PZEM`, diferente da caldeira PICO e da OnOfre 32 (8 MB). Traz o mesmo que a OnOfre PZEM do ESP8266: relés e botões, KNX, o contador PZEM v1 e v3 com o ecrã OLED, e as válvulas como relés. No arranque encontra sozinha o PZEM v3 e o ecrã. Não traz sensores, radares, contador de água, fita LED, caldeira, inversor Deye nem rega programada. **Ainda por testar numa placa PICO com um PZEM**: diz-nos se o PZEM e o ecrã aparecem sozinhos e se as leituras batem certo.

## [9.279] - 2026-12-16

### Changed
- New image `ESP32_PICO_8M_HEAT_RELEASE` for an ESP32-PICO with 8 MB of in-package flash (ESP32-PICO-V3-02, PICO-MINI-02). Panel label **OnOfre Climate PICO** (boiler images are named OnOfre Climate; PICO tells this board apart). OTA variant `ESP32-PICO-8M-HEAT`. Same modules as `ESP32_BOILER_RELEASE`: the boiler, the room thermostat, their screens, relays, KNX and the temperature probes (DS18B20, DHT, SHT4x). Energy, irrigation valves, the LED strip, the radars, the time-of-flight sensors, the water meter and the irrigation scheduler stay out. Partition table `partitions_custom.csv` (two 3.2 MB OTA slots). Flash is DIO at 40 MHz, the mode the in-package flash and the 4 MB PICO image use; the generic 8 MB image stays QIO. PSRAM is not enabled: a module without it does not boot when the core requires it, and this image does not need the extra heap. GPIO 6–11 (the flash) and GPIO 16/17 (PSRAM chip-select and clock, when the 2 MB is fitted) are not offered. GPIO 20 is offered; the PICO-V3 brings it out and the WROOM table does not. It does not share updates with `ESP32-BOILER` or `ESP32-C6-CLIMATE`. The version is unchanged.
- M5Stack NanoC6 (ESP32-C6, 4 MB of flash) as a water meter again: env `ESP32C6_NANO_WATER`, panel label **OnOfre Mini Water**, OTA variant `ESP32-C6-NANO` (the name a board already on this image asks for). Partition table `partitions_custom_c6.csv` (two 1.75 MB slots). The DevKitC-1 board file says 8 MB and the other C6 product images are built for 16 MB; this one sets `board_upload.flash_size` to 4 MB, so the image header says 4 MB. Grove I2C is SDA GPIO2 / SCL GPIO1. Flavor is the OnOfre Water set (`FEATURES_EXPLICIT` + `WITH_WATER_METER`) without the Unit C6L display and LoRa radio. A fresh board comes up as a water meter (`WATER_METER_MODE`). Wi-Fi setup stays the access point: Bluetooth setup is the 8 MB-and-up base and does not fit this slot. Built here, after the Deye poller left: image 1,525,216 B of a 1,835,008 B slot (headroom 309,792 B). The application and bootloader headers both say 4 MB. OnOfre Water and OnOfre Mini Water read the water meter only: `NO_DEYE_SOLARMAN` turns off the Wi-Fi inverter poller, which is otherwise compiled into every ESP32 image. Relays, KNX, the other sensors, energy, the scheduler, the strip and both Deye readers stay out. Wi-Fi setup is unchanged (access point on the NanoC6, Bluetooth on the Unit C6L). The Unit C6L display still shows the signal and the meter. A stored feature of a removed type is kept and shown greyed out. The panel offers the water meter plus Wi-Fi, MQTT, the cloud and the system screens.
- Panel labels (`ONOFRE_FLAVOR_LABEL`): `ESP32C6_EASYHAN_RELEASE` is **Nikito Easy HAN**, and `ESP32C6_UNITC6L_WATER` is **OnOfre Water**. The panel and the captive portal show those labels. OTA variants stay `ESP32-C6-EASYHAN` and `ESP32-C6-UNITC6L`. Environment names and partition tables are unchanged.
- OnOfre Garden (`ESP32C6_IRRIGATION`, and `ESP32C6_IRRIGATION_DEBUG`, which extends it) no longer carries energy: the PZEM-004T v1 and v3, the PZEM OLED, and the Deye inverter poller over Wi-Fi. The Bluetooth reader was never in this image, and the HAN reader was already out. The irrigation scheduler, garden valves, relays, KNX and the sensors stay. The OTA variant stays `ESP32-C6`. A stored energy feature is kept and shown greyed out.
- OnOfre Bridge (`ESP32C6_DEYE_8M`) no longer carries the PZEM. The PZEM OLED stays out (`NO_OLED_DISPLAY`). Both Deye readers (Wi-Fi Solarman and Bluetooth), KNX, and both ways of setting up Wi-Fi stay. The OTA variant stays `ESP32-C6-DEYE-8M`. A stored PZEM is kept and shown greyed out.
- OnOfre 32 (4 MB) (`ESP32_4M_RELEASE`, OTA variant still `ESP32-4M`): the PZEM, its SSD1306 OLED and the Deye inverter poller over Wi-Fi are out. Relays, KNX, the sensors, the garden valves, the LED strip and the boiler logic stay; the Caldeira and Clima screens stay out, as before. A stored PZEM, display or Deye feature is kept and shown greyed out. The Bluetooth Deye reader was never in this image. `ESP32_4M_DEBUG` is unchanged.
- New image `ESP32C6_RELEASE`, label **OnOfre C6**, OTA variant `ESP32-C6-ONOFRE`, 16 MB (`partitions_custom_c6_16m.csv`, two 4 MB slots). The same modules as OnOfre 32 (8 MB) (`ESP32_RELEASE`), including the irrigation scheduler, the LED strip (CORE3 NeoPixelBus), the boiler and room thermostat with their screens, PZEM v3 and its OLED, the sensors, KNX and both Deye readers. Wi-Fi can be set up both ways, like OnOfre Bridge: the access point and Bluetooth (`ONOFRE_PROV_BOTH`, the same NimBLE provisioning flags). It does not share updates with the classic ESP32 or with the other C6 images. Left out because the board cannot do them: PSRAM (this 16 MB C6 module has none; `BOARD_HAS_PSRAM` would look for it at boot) and PZEM-004T v1 (hard-wired to GPIO26/27, which are flash pins on the C6; a stored v1 meter stays and shows greyed out, v3 stays). The release workflow publishes `ONOFRE_ESP32-C6-ONOFRE_RELEASE_<version>.bin` and the webflash image. CloudIO has to know the variant `ESP32-C6-ONOFRE` before an automatic update is served. Nothing here bumps the version, tags, or uploads firmware.

### Fixed
- Web panel, Caldeira: «Sondas, ligações, potências e ecrã» (Ajustes) opened and then closed on the next state read. The screen is redrawn every 3 s from `/boilerstate`, and that `<details>` was created closed, so the block collapsed and a pin, probe or power still being edited was discarded. While it is open the form stays; the redraw updates the LCD copy and the probe list in place. Fita LED: «Geometria e paleta própria» stays open across a full redraw of that screen (a failed read of the strip). The 3 s LED read already updated the controls in place. Motor («Ligações e instalação») and Rega (an open program) already remembered what was expanded; their live updates do not rebuild those blocks. Panel script only, in flash. The ESP8266 images do not link these screens, so their static RAM is unchanged.

### Para testers
- Nova imagem da caldeira para ESP32-PICO com 8 MB (PICO-V3-02, PICO-MINI-02). No painel chama-se OnOfre Climate PICO. A atualização é `ESP32-PICO-8M-HEAT`, diferente da caldeira de 4 MB e da do C6. Traz a caldeira, o termóstato, os ecrãs, os relés, o KNX e as sondas. Não traz energia, válvulas, fita LED nem os outros sensores que a imagem de 4 MB também não traz. A flash grava-se em DIO a 40 MHz. Os pinos 6 a 11 e os pinos 16 e 17 não se escolhem (são a flash e a PSRAM dentro do módulo).
- OnOfre Water e OnOfre Mini Water passam a fazer só leituras de água. O inversor Deye por Wi-Fi, que estas imagens ainda traziam, sai. O que já estava gravado de outra função mantém-se e aparece a cinzento. O painel fica com o contador de água, o Wi-Fi, o MQTT e o sistema.
- Nova imagem OnOfre Mini Water para a M5Stack NanoC6 (C6 de 4 MB): contador de água, como a OnOfre Water, sem o ecrã e sem o rádio LoRa da Unit C6L. O Grove fica nos pinos 2 (SDA) e 1 (SCL). Uma placa nova arranca já como contador de água. A configuração do Wi-Fi é pelo ponto de acesso. Quem já tinha esta placa continua a pedir a atualização `ESP32-C6-NANO`.
- No painel e no portal de configuração, o EasyHAN passa a chamar-se Nikito Easy HAN e o contador de água da Unit C6L passa a chamar-se OnOfre Water. Cada placa continua a pedir a mesma atualização.
- OnOfre Garden: deixa de trazer energia (contador PZEM, o ecrã OLED do PZEM e o inversor Deye por Wi-Fi). A rega programada, as válvulas, os relés, o KNX e os sensores ficam. O que já estava gravado de energia mantém-se e aparece a cinzento. A atualização continua a ser a mesma (`ESP32-C6`).
- OnOfre Bridge: deixa de trazer o PZEM. O inversor Deye (por Wi-Fi e por Bluetooth), o KNX, o ponto de acesso e a configuração do Wi-Fi por Bluetooth ficam. O ecrã OLED continua de fora. Um PZEM já gravado mantém-se e aparece a cinzento. A atualização continua a ser `ESP32-C6-DEYE-8M`.
- OnOfre 32 (4 MB): deixa de trazer o PZEM, o ecrã OLED e o inversor Deye por Wi-Fi. Os relés, o KNX, os sensores, as válvulas, a fita LED e a caldeira ficam; os ecrãs Caldeira e Clima continuam de fora. O que já estava gravado mantém-se e aparece a cinzento. A imagem de depuração (`ESP32_4M_DEBUG`) não muda.
- Nova imagem OnOfre C6, com 16 MB: as mesmas funções da OnOfre 32 (8 MB), incluindo a rega programada, e a configuração do Wi-Fi pelo ponto de acesso e por Bluetooth. Não traz PSRAM (esta placa C6 não a tem). O PZEM v1 não funciona no C6 (os pinos são da flash) e aparece a cinzento; o v3 fica. Não partilha atualizações com a ESP32 de 8 MB nem com as outras imagens C6. Grava-se por USB; a atualização pelo ar só começa quando a CloudIO conhecer a variante `ESP32-C6-ONOFRE`.
- Na Caldeira, em Ajustes, «Sondas, ligações, potências e ecrã» abria e fechava sozinho passado um instante, quando o painel voltava a ler o estado. Agora fica aberto: dá para mudar pinos, sondas e potências sem a secção se fechar. O ecrã da caldeira e a lista de sondas continuam a atualizar. Na fita LED, «Geometria e paleta própria» também fica aberta.

## [9.278] - 2026-12-16

### Changed
- Flavor names on the panel (`ONOFRE_FLAVOR_LABEL`): ESP8266 HAN and C3 HAN are **OnOfre Han**, the generic 8 MB ESP32 is **OnOfre 32 (8 MB)**, the generic 4 MB ESP32 is **OnOfre 32 (4 MB)**, the boiler image is **OnOfre Climate**, the SP803E is **OnOfre SP803E LED**, the C3 LED image is **OnOfre LED**, the C6 irrigation image is **OnOfre Garden**, and the Deye image is **OnOfre Bridge**. OnOfre, OnOfre PZEM and Onofre Motor were already named that way. OTA variant strings are unchanged, including `ESP8266` for the generic ESP8266.
- Onofre Motor (`ESP32_MOTOR_RELEASE`) keeps the motor, KNX, relays and buttons. Energy (PZEM, its OLED, the Deye poller), the sensors, the boiler and room thermostat, the LED strip and the irrigation valves are out. A stored feature of one of those stays in the configuration and shows greyed out.
- OnOfre Climate (`ESP32_BOILER_RELEASE`) no longer carries energy or irrigation valves. The boiler, the room thermostat, their screens, the temperature probes, relays and KNX stay. The Deye poller that 9.275 added to this image is out; a house with a Deye uses OnOfre Bridge. New image `ESP32C6_CLIMATE_RELEASE`, the same modules on a 16 MB C6, label **OnOfre Climate**, OTA variant `ESP32-C6-CLIMATE`. It does not share updates with `ESP32-BOILER`.
- OnOfre LED (`ESP32C3_LED_RELEASE` and `ESP32C3_LED_DEBUG`) keeps relays, KNX, the access point and the LED strip. Energy, sensors, irrigation valves and the HAN reader are out. New image `ESP32C6_LED_RELEASE`, the same modules on a 16 MB C6, the same label **OnOfre LED**, OTA variant `ESP32-C6-LED` (the strip library there is the CORE3 branch). It does not share updates with `ESP32-C3`.
- OnOfre Bridge (`ESP32C6_DEYE_8M`) has KNX again, and Wi-Fi can be set up both ways: the access point (JustWifi, captive portal) and Bluetooth (WiFiProv on NimBLE, the same provisioning flags as before). `ONOFRE_PROV_BOTH` is this image only; every other image still has one or the other. NimBLE still reads the inverter. JustWifi owns the station and the access point; a network received over Bluetooth is stored and then reloaded onto JustWifi. The build is a 16 MB layout (`partitions_custom_c6_16m.csv`). The OTA variant stays `ESP32-C6-DEYE-8M`, so a board already on this image keeps asking for it. A board flashed with the old 8 MB table does not grow that table by OTA; moving onto the 16 MB table needs a USB erase. The published full-flash file is for a 16 MB module.
- EasyHAN (`ESP32C6_EASYHAN_RELEASE`) is the HAN reader and Bluetooth Wi-Fi setup, the same functions as the other HAN images. Relays, PZEM, Deye, sensors and valves are out. The board's UART, RS-485 enable and status LED are unchanged. It stays 8 MB, variant `ESP32-C6-EASYHAN`.
- New image `ESP32C6_HAN_RELEASE`, label **OnOfre Han**, OTA variant `ESP32-C6-HAN`: HAN reader and Bluetooth Wi-Fi setup, no access point, 16 MB. The meter UART is RX GPIO21 / TX GPIO7, the pair the other ESP32 HAN images open. It does not share updates with EasyHAN, the C3 HAN image or the ESP8266 HAN image.
- Every C6 product image except EasyHAN is built for 16 MB (`partitions_custom_c6_16m.csv`, two 4 MB slots). OnOfre Garden (`ESP32C6_IRRIGATION`) was a 4 MB layout and OnOfre Bridge was 8 MB. The Garden OTA variant stays `ESP32-C6`. A board that still has the old partition table can take the new application only when it fits the slot it already has; the table itself changes with a USB erase. The release workflow publishes the three new images (`ESP32-C6-HAN`, `ESP32-C6-CLIMATE`, `ESP32-C6-LED`) and the 16 MB Garden and Bridge files. Nothing here bumps the version, tags, or uploads firmware.
- The generic ESP8266 image (`ESP8266_RELEASE`, and the same flavor on `ESP8266_TEST` / `ESP8266_DEBUG`) is now called **OnOfre**. The panel and the captive portal show that label (`ONOFRE_FLAVOR_LABEL`). The OTA variant stays `ESP8266`: the update URL is still `https://cloudio.bhonofre.pt/firmware/update/latest` with the `x-ESP8266-version` header, and `/config` still reports `"mcu": "ESP8266"`. The modules that already update on that route keep doing so.
- PZEM leaves OnOfre. `WITH_PZEM` and the PZEM libraries are gone from `flavor_esp8266`, so the panel no longer offers «Contador PZEM» there. A PZEM stored on a general board is kept and shown greyed out. The drivers 9.277 stopped compiling on this chip stay out: TMF882X, LD2410, LD2420, LD2412 and TOFSENSE.
- New image `ESP8266-PZEM_RELEASE` (and `ESP8266-PZEM_DEBUG`), label **OnOfre PZEM**, OTA variant `ESP8266-PZEM`. It carries the relays, KNX (the board has relays), the PZEM-004T v1 and v3, and the SSD1306 status display, plus the usual base (Wi-Fi, MQTT, cloud, web panel, OTA). It does not carry the HAN reader, the other sensors or the irrigation scheduler. The release workflow publishes it as `ONOFRE_ESP8266-PZEM_RELEASE_<version>.bin` under `FIRMWARE/ESP8266-PZEM/`. A device asks `https://cloudio.bhonofre.pt/firmware/update/latest?variant=ESP8266-PZEM`. CloudIO has to know that variant before an automatic update is served. A board gets this image by file upload or USB; it does not move by itself. After the next OnOfre update, a general board that was using a PZEM keeps the configuration and stops reading the meter. Built here against 9.277: static RAM 40,236 bytes (.data 1,648 + .rodata 7,532 + .bss 31,056), application `.bin` 814,928 (sketch slot 1,044,464). `ESP8266_RELEASE` static RAM stays 40,044. `ESP8266-HAN_RELEASE` static RAM is 40,476 after its panel label became OnOfre Han (40,488 before that shorter name).

### Para testers

- Onofre Motor: fica só com o motor, o KNX, os relés e os botões. Deixa de trazer energia (PZEM e Deye), sensores, caldeira e termóstato, fita LED e válvulas de rega. O que já estava gravado mantém-se e aparece a cinzento.
- OnOfre Climate (caldeira e termóstato, na ESP32 e numa imagem nova para o C6 de 16 MB): deixa de trazer energia e válvulas de rega. A caldeira, o termóstato, as sondas, os relés, o KNX e o ponto de acesso ficam. As duas têm o mesmo nome no painel e não partilham atualizações.
- OnOfre LED, no C3 e numa imagem nova para o C6 de 16 MB: relés, KNX, ponto de acesso e fita LED. Sem energia, sem sensores, sem válvulas e sem contador HAN. As duas têm o mesmo nome; cada placa atualiza pela sua imagem.
- OnOfre Bridge (o inversor Deye no C6): passa a ter KNX, o ponto de acesso e a configuração do Wi-Fi por Bluetooth (as duas). O leitor Bluetooth do inversor fica. A flash da imagem passa a 16 MB. Quem já está nesta imagem continua a pedir a mesma atualização; mudar da tabela de 8 MB para a de 16 MB faz-se por USB.
- EasyHAN: fica com as mesmas funções das outras imagens HAN, o contador e a configuração do Wi-Fi por Bluetooth. Os pinos e os LEDs de estado continuam a ser os da placa. Deixa de trazer relés, PZEM, Deye, sensores e válvulas. Continua com 8 MB.
- Nova imagem OnOfre Han no C6: só o contador HAN e a configuração por Bluetooth, sem ponto de acesso, com 16 MB. Não é o EasyHAN.
- As outras imagens C6, excepto o EasyHAN, passam a 16 MB. A rega (OnOfre Garden) usava 4 MB e a Bridge usava 8 MB. Uma placa já gravada com a tabela antiga só muda de tabela por USB; a atualização pelo ar substitui a aplicação se ela couber na ranhura que a placa já tem.
- Nomes no painel: o ESP8266 HAN e o C3 HAN passam a OnOfre Han, a ESP32 de 8 MB a OnOfre 32 (8 MB), a de 4 MB a OnOfre 32 (4 MB), a caldeira a OnOfre Climate, a SP803E a OnOfre SP803E LED, a fita do C3 a OnOfre LED, a rega a OnOfre Garden e o Deye a OnOfre Bridge.
- O ESP8266 geral passa a chamar-se OnOfre e deixa de trazer o PZEM. O PZEM que já estivesse gravado mantém-se e aparece a cinzento.
- Nova imagem OnOfre PZEM no ESP8266: relés, KNX, PZEM e o ecrã OLED. Não traz o contador HAN, os outros sensores nem a rega. Uma placa que usava o PZEM na imagem geral não muda sozinha para esta; grava-se por ficheiro ou USB.

## [9.277] - 2026-12-16

### Changed
- The generic 8 MB ESP32 (`ESP32_RELEASE`, and the `ESP32_TEST` and `ESP32_DEBUG` envs) carries the irrigation scheduler again (`-D WITH_IRRIGATION`): programs, rain skip, «Regar agora», the Rega screen of the panel and the scheduler's Home Assistant entities, on the garden valves and rain sensor it already had. The 4 MB ESP32 and every other image keep the valves as plain relays and keep a stored schedule untouched. `tools/check_flavor_symbols.py` now requires the scheduler in the generic 8 MB image instead of forbidding it.
- The HAN reader is compiled only into the HAN images: `ESP8266-HAN_RELEASE` / `ESP8266-HAN_DEBUG`, `ESP32C3_HAN` and `ESP32C6_EASYHAN_RELEASE`. There is no other C6 HAN image. `WITH_HAN` is opt-in in `include/Features.h` (the same way as the irrigation scheduler); `NO_HAN` is no longer read. Every other image leaves the reader out. A stored meter is kept and shown greyed out. OTA variant names are unchanged (`ESP8266-HAN`, `ESP32-C3-HAN`, `ESP32-C6-EASYHAN`, and the images that never had one).
- `ESP32C3_HAN` carries the HAN reader and Bluetooth Wi-Fi setup only, like the ESP8266 HAN image plus provisioning. The LED strip is not in that image. `ESP32C3_LED_RELEASE` and `ESP32C3_LED_DEBUG` keep the strip.
- SHT4x is out of every HAN image. No HAN board has one. The ESP8266 HAN reader no longer measures a sensor on the board, and that image no longer links the Sensirion library. EasyHAN ignores it too. Where the I2C module stays, the LTR303 stays with it (`WITH_SHT4X` is the SHT4x, and it is off when the image has the HAN reader).
- The generic ESP8266 (`flavor_esp8266`: `ESP8266_RELEASE`, `ESP8266_TEST`, `ESP8266_DEBUG`) no longer compiles the drivers `Sensor::isSupportedOnCurrentTarget` refuses on that chip: TMF882X, LD2410, LD2420, LD2412 and TOFSENSE. They were not supported. KNX and the PZEM stay, and the flavor is not renamed.

### Para testers

- ESP32 de 8 MB: volta a ter a rega programada (programas, saltar o ciclo quando chove, «Regar agora», ecrã Rega e entidades do programador no Home Assistant), nas válvulas e no sensor de chuva que a placa já tinha.
- Na ESP32 de 4 MB e nas outras imagens as válvulas continuam relés simples; os programas de rega já gravados ficam na configuração e não passam a correr.
- O contador HAN fica só no ESP8266-HAN, no ESP32-C3-HAN e no EasyHAN C6.
- Nas outras imagens, um contador já configurado continua guardado e aparece a cinzento no painel («não suportado»), sem arrancar.
- O ESP32-C3-HAN fica só com o contador e a configuração do Wi-Fi por Bluetooth, e deixa de trazer a fita LED; a fita continua na imagem C3 · Fita LED.
- As imagens HAN deixam de trazer o SHT4x (nenhuma placa HAN o tem), e o ESP8266-HAN deixa de medir a temperatura e a humidade da própria placa; o sensor de luminosidade fica como estava.
- A ESP8266 genérica deixa de trazer distância (TMF882x), presença (LD2410, LD2420 e LD2412) e distância laser (TOFSense), que esta placa nunca suportou; o KNX e o PZEM ficam.

## [9.276] - 2026-12-16

### Changed
- Web panel and HTTP API: no password by default, as on a Shelly. The protection is now a choice, «Proteger o painel com palavra-passe» in Sistema → Acesso ao painel (off by default; the user name and password show only when it is on, and turning it on needs a password). An empty `apiPassword` means no password, so the configuration file keeps its format: it is written only when set, and a firmware before 9.275 reads its absence as its old `admin` / `xpto` after a downgrade. Migration after OTA: a board that still had the factory pair `admin` / `xpto`, or no `apiPassword` in its file, comes up open; a board whose owner chose another password stays protected with it. New boards are born open. `POST /config` takes `apiAuth` (boolean): `false` turns the protection off, a new `apiPassword` turns it on, `true` with no password to ask for is refused before anything changes; a change still restarts the device, as a credential change always did. `GET /config` reports `apiAuth` (the panel only; the cloud sync payload is unchanged) and, as before, never returns a password: Wi-Fi, MQTT, CloudIO, access-point and panel passwords stay out of `/config` and `/backup`. Rules in include/PanelAuth.h, pinned by tools/test_panel_auth.py (host C++ test plus source contracts). ESP8266 static RAM unchanged (ESP8266_RELEASE 40520 B, ESP8266-HAN_RELEASE 40644 B).

## [9.275] - 2026-12-16

### Changed
- `ESP32_BOILER_RELEASE` (OTA variant `ESP32-BOILER`) now carries the Deye inverter poller over Wi-Fi (Solarman logger, by IP): `NO_DEYE_SOLARMAN` is gone from that env, so a boiler or room-thermostat board can read a Deye in the same house. `/config` reports `deyeSupport`, «Adicionar função» offers «Inversor Deye (por IP)», `/js/flavor-deye.js` is served and the «Inversor» tab shows next to «Caldeira» / «Clima» once the feature exists. The Bluetooth reader (`DEYE_BLE_SUPPORT`) stays out. About 26 KB: OTA headroom 269 680 → 243 520 bytes (slot 1 835 008). No other image changes; only the SP803E still says `NO_DEYE_SOLARMAN`. Pinned by tools/test_boiler_flavor.py, tools/test_sp803e.py and the ELF symbol check (tools/check_flavor_symbols.py now requires `Sensor::deyeSolarmanLoop` in the boiler image). (#266)

## [9.274] - 2026-12-16

### Fixed
- Web panel v2, HAN card: the tariff registers were labelled against the E-Redes convention. rate2 (3243 kWh on the reference meter) showed as «Cheias» and rate3 (7160 kWh) as «Ponta»; the «tarif» chip, the current-period highlight and the per-period contracted power (demandControlT2/T3) had the same swap. E-Redes numbers the periods 1 = Vazio, 2 = Ponta, 3 = Cheias (DEF-C44-509; OBIS 1.8.1/1.8.2/1.8.3), and the card now reads them in that order: Vazio, Ponta, Cheias. MQTT keys and the Home Assistant entities (Off Peak / Peak / Middle, unique_ids rate1..rate3) were already right and are unchanged. Pinned by tools/test_han_tariffs.py. (#263)

## [9.273] - 2026-12-16

### Fixed
- Web panel v2, HAN card on Início (#261): the «Contrato e leituras» table kept the v1 markup with no v2 CSS, so headers and rows ran together ("Vazio4.6 kVA5304.472 kWh"). Period, reading and contracted power are now laid out as rows, the contracted power is said once when the three registers agree (a column only when they differ), the current period is marked, the flow («a consumir da rede») is a pill (amber drawing, green exporting), energies read to three decimals with grouped thousands, and the spacing follows the other v2 cards. The headline power is no longer repeated under «Instantâneo». The PZEM and Deye cards on Início share the same spacing.
- Web panel v2, fixed-function builds (#261): «Adicionar» (Funções), the «Adicionar função» link on Início's empty state and «Usar este pino» on Pinos are no longer shown where the firmware has nothing to add (the ESP8266-HAN image: /config lists only the "han" module) or where no free GPIO is left for the drivers that need one. On such a build Pinos only offers moving the HAN meter's own pins. Panel only: the firmware already refuses every other feature there, and /config is unchanged.

## [9.272] - 2026-12-15

### Added
- Web panel v2 (#256): new shell with Início, Funções, Pinos, Wi-Fi, MQTT and Sistema, light/dark theme, sidebar on desktop and tab bar on mobile. `pins.js` (Pinos) and `wizard.js` (function editor and «Adicionar função») load on demand from their own routes.
- Panel v2 flavor screens (#258), loaded only when opened and served only by the builds that carry them: Fita LED / SP803E (colour, effects, scenes, microphone, LED types), Caldeira and Clima (modes and weekly schedule), Rega (C6) and Deye.
- New image `ESP32_BOILER_RELEASE`, OTA variant `ESP32-BOILER` (#258): the boiler controller and room thermostat with the Caldeira/Clima screens. The generic 4 MB image keeps the boiler logic without those screens (`NO_PANEL_HEAT`).
- Onofre Motor (#257): a DC gate/door motor on a BTS7960 H-bridge, new image `ESP32_MOTOR_RELEASE`, OTA variant `ESP32-MOTOR` (classic ESP32, 4 MB). Soft start and deceleration, a pause before reversing, anti-crush on the bridge current, end-stops, photocell, step-by-step button and auto-close (off by default). MQTT `onofre/<chip>/motor/*`, a Home Assistant cover with 17 entities, `/motor/*` web API and the panel's «Motor» screen. Safety: a saturated current reading counts as overcurrent; a broken sensor blocks auto-close; a timeout with end-stops is a fault; crossed or both-active end-stops stop the motor; retained MQTT commands are ignored for 2 s after subscribing. Based on Nuno Barradas's BTS7960 gate controller.
- Thermostat and boiler modes and weekly schedule (#255): off, manual, schedule, away and frost; 7 days × up to 6 periods; temporary override; ESP-NOW `HEAT_SYNC` between owner and follower. Irrigation «Regar agora» takes a duration. `/config` and `/api/info` report `flavorUi`.
- `GET /api/pins` (#254): what each GPIO can do and its warnings, per chip, with what uses it. The classic ESP32 no longer offers GPIO 20, 37 and 38, which the WROOM-32 does not have.
- Captive portal v2 (#253), showing the firmware flavor, streamed from flash in chunks (never built in RAM).
- Panel static files with ETag/304 (#251) instead of `no-store`, a loading skeleton, and reopening by itself after a restart.

### Fixed
- Heating: the room setpoint on a follower boiler is no longer reverted by acceptSync (#259). While the paired thermostat owns the mode and schedule, the boiler's «Setpoint Sala» (`spRoom` on `/boiler/set`, `sp_sala` in Home Assistant) is a read-only copy: a write is now refused, logged and the real value republished, instead of being stored and silently replaced on the next HEAT_SYNC.
- Captive portal: the SSID and the device name are HTML-escaped (#249). A neighbouring network named `<img src=x onerror=...>` ran script on the setup page.

## [9.271] - 2026-12-15

### Changed
- HAN meter: one reading in every image that carries the reader. The line (8N1 or 8N2) and the meter type (single or three-phase) are worked out from the meter's own answers, as only the EasyHAN C6 did, and a three-phase meter reports each phase: voltage, current, import and export power and power factor of L2 and L3, the sum of the currents, and the fourteen per-phase entities in Home Assistant. The ESP8266-HAN image read every meter as single-phase and left the other two phases out. The ESP8266 keeps the new keys and entity names in flash: its static RAM does not grow.

### Fixed
- ESP8266-HAN and ESP32-C3-HAN: the setup page refused every save («Preenche o nome e a rede Wi-Fi…») and showed no form. Since 9.234 setup asks a board with no template for one, but the HAN form has no template field, and the HAN image never recorded its own. It now records `HAN_MODULE` by default, on a new board and on a stored configuration that still reads «no template» (it keeps the features it has). Nothing is asked.

## [9.270] - 2026-12-15

### Changed

- SP803E (`ESP32_SP803E_RELEASE` only): the image no longer carries the modules an LED-strip controller never uses. Left out, with their libraries: the boiler / OpenTherm and the room thermostat (`BOILER_SUPPORT` unflagged for this env), every sensor driver (DHT, DS18B20, HC-SR04 and the binary inputs, SHT4x, LTR303, LD2420/LD2412, LD2410, TMF882x, TOFSense, the LDC1612 water meter), the PZEM energy meters with their OLED display, and the Deye inverter poller over Wi-Fi. The env says so with the legacy `-D NO_<MODULE>` flags (`include/Features.h`) and its `lib_deps` no longer lists DHT, DallasTemperature, PZEM, SHT4x/Sensirion, SSD1306/GFX, NewPing, TMF882x and LD2410. Measured on the same tree, image 1 744 800 B to 1 543 824 B (-200 976 B; OTA slot headroom 90 208 B to 291 184 B) and static RAM 81 356 B to 66 980 B. By module, each built alone: boiler + thermostat -74 000 B, sensor drivers and libraries -99 184 B, Deye -26 112 B.
- New `WITH_DEYE_SOLARMAN` switch in `include/Features.h` for the Deye Wi-Fi poller: on for every ESP32-family image exactly as before (both the legacy and the `FEATURES_EXPLICIT` mode), off only where an env says `-D NO_DEYE_SOLARMAN`. `deyeSupport` in `/config` is reported only by images that carry it (the panel already read it as «not supported» when absent), and `DEYE_BLE_SUPPORT` refuses to build without it.
- Nothing is lost on a board that had one of these features. A stored feature whose driver is not in the image goes through the existing «unsupported» path (`Sensor::isSupportedOnCurrentTarget`, `StoredFeatures.h`): it is kept in the configuration exactly as stored, greyed out in the panel, never started or announced, written back on every save and in the backup, and runs again on an image that has the driver. A POST for a driver the image lacks is refused as on any other build. The boiler keeps its own stored file untouched.
- `tools/check_flavor_symbols.py` knows the SP803E: it fails the build when a symbol of any left-out module is linked (the boiler and the Deye poller are checked by a second pattern list, since they are not modules `/config` names) and when the strip or its audio analyser is missing. Tests: `tools/test_sp803e.py` (flags, libraries, `Features.h` on the host, the kept-feature path, the symbol check); `test_solarman_v5.py`, `test_led_types.py` and `test_features.py` follow the new guard and the third NeoPixelBus pin.
- Not changed: `ESP32_RELEASE`, `ESP32C3_LED_RELEASE`, `ESP8266_RELEASE` and `ESP8266-HAN_RELEASE` build to the same image and static RAM size as before (only the embedded build stamp and image hash differ), and the two C6 images built for comparison (`ESP32C6_DEYE_8M`, `ESP32C6_UNITC6L_WATER`) have identical section and symbol sizes. Still in the SP803E image on purpose: the actuators, KNX, the HAN reader and the valve plumbing of `Irrigation.cpp` (about 6 KB; the scheduler itself was never in it) because the panel, the cloud and the backup still go through them.

### Para testers

- SP803E: a placa deixa de ter caldeira e termóstato, os sensores (temperatura, movimento, nível, radar, contador de água, etc.), o contador PZEM e o ecrã OLED, e o leitor do inversor Deye. A fita, os efeitos (incluindo os do microfone), o botão, o MQTT/Home Assistant/CloudIO, o OTA, o painel e o provisionamento por Bluetooth ficam como estavam. Ganha-se cerca de 196 KB de imagem e 14 KB de RAM. Se uma placa tinha uma destas funções configuradas, continua guardada na configuração e aparece a cinzento no painel («não suportado»), sem arrancar; voltando (por USB) a uma imagem que a tenha, como a ESP32 4 MB genérica, volta a funcionar sem reconfigurar. Verificar: a fita liga e muda de efeito, `wifiRssi` e `model` chegam à cloud, e uma atualização por OTA acaba bem.

## [9.269] - 2026-12-15

### Added

- SP803E (`ESP32_SP803E_RELEASE` only): music-reactive LED effects from the board's analog microphone, behind a new `-D AUDIO_REACTIVE` flag that no other env sets (their effect list, image and behaviour are unchanged). Five effects are appended to the list as ids 31 to 35 (no existing id moves, v9 configs load as before): `VU Bar`, `Beat Pulse`, `Spectrum`, `Sound Sparkle` and `Sound Wave`. They use the palette, colour 2 (background) and colour 3 (highlight) like the others, and fall back to a calm breathing wash when the microphone reads silence or is absent.
- The microphone is on GPIO36 (ADC1 channel 0; `SP803E_MIC_PIN` in `include/AudioInput.h`, an ADC1 pin checked at compile time). It was found on one board by sweeping the ADC1 pins: GPIO36 sits at a mid-scale bias (about 1400 counts at 11 dB) and moves with sound; the others read near zero or float. It is sampled by the I2S peripheral's built-in ADC mode over DMA (the ADC runs at about 20 kHz there and the task averages pairs down to 10 kHz), by a small task on core 0 that only runs while the strip is on, the microphone switch is on and a segment shows a reactive effect (it stops 10 s after that, and gives the I2S and the ADC back). ADC2 is never used.
- `include/AudioReactive.h` (pure C++, host-tested): DC removal, a noise floor that follows the quiet moments, an adaptive peak (automatic gain) with a fixed minimum range, a smoothed volume, bass / mid / treble from seven Goertzel bins (100 and 150 Hz; 600, 1200 and 2000 Hz; 3000 and 4000 Hz) and a beat detector with a 200 ms refractory time. No FFT: the Goertzel bins cost about 0.4 ms per 20 ms block.
- Settings stored with the strip (additive: `mi` microphone on, default on; `mg` sensitivity 0..255, default 128 = neutral, 0 = x0.25, 255 = about x4). In the device panel (strip settings): a microphone switch, the sensitivity slider and a live line with the sampling rate, the DC base, the noise floor and the signal in ADC counts, to check the pin. Over MQTT / the cloud: `"mic": true|false` and `"micGain": 0..255` in the command and in the state; Home Assistant discovery adds a `sensibilidade do microfone` number (`.../led/micgain`, `.../led/micgain/set`) like the speed and intensity sliders. The effects list shows the new names only on this board.
- Host tests: `tools/test_audio_reactive.py` (synthetic silence, stuck pins, tones per band, 120 bpm bursts, steady noise, automatic gain, sensitivity, and the effects on synthetic frames), and a contract that `AUDIO_REACTIVE` is set only in the SP803E env.
- The cloud sync now carries the Wi-Fi signal (`wifiRssi`, dBm, only while
  connected) and, for boards whose build names it, the hardware model
  (`BOARD_MODEL`; the SP803E reports `SP803E`). The CloudIO panel showed both as
  «não reporta» for EasyIot boards. Needs the CloudIO release that stores them;
  an older cloud ignores the two extra fields.

### Para testers

- SP803E: há cinco efeitos novos no fim da lista, **VU Bar**, **Beat Pulse**, **Spectrum**, **Sound Sparkle** e **Sound Wave**, que reagem ao microfone da placa (palmas, música). Na roda dentada da fita há o interruptor do microfone e a sensibilidade; por baixo vê-se a taxa de amostragem, a base, o ruído e o sinal. Sala calada: o sinal fica baixo e estável; uma palma faz o sinal subir várias vezes. O microfone só trabalha enquanto um efeito sonoro estiver ativo.

## [9.268] - 2026-12-14

### Fixed

- ESP8266 (`ESP8266`, `ESP8266-HAN`): a board died of the soft watchdog inside `MDNS.update()`, reached from `loopWiFi()`, right after its Wi-Fi link dropped, and stayed off the cloud (a 9.264 ESP8266-HAN; decoded against a 9.264 build: loop → loopWiFi → MDNS.update → MDNSResponder::_process, pc just after _updateProbeStatus). The responder was only ever started on a connection and never stopped on a disconnection, so it went on probing and announcing with no link, and every multicast send busy-waits up to 50 ms per interface without yielding (SoftAP included). It is now updated only while Wi-Fi is connected with a valid IP (`include/MdnsGuard.h`), closed on `MESSAGE_DISCONNECTED` (and when the link is found dead in the loop), and rebuilt at most once every 10 s: a link that flaps used to rebuild it, with three probes and eight announcements, at every reconnection. A rebuild asked for too soon waits; it is not lost. The ESP32 family is untouched.
- Restart report (ESP8266): a crash line now also says which step of `loop()` the board was in and for how long (`ph mdns 3150ms`: routines, wifi, mdns, mdns-ini, ota, web, mqtt, descoberta, atuadores, led, sensores, i2c, setup, or fora when it was between two passes in the SDK). A soft watchdog's pc says where the CPU was, not where the time went. The report text and the phase names now live in flash, so the static RAM does not grow (ESP8266: -44 B on `ESP8266-HAN`, -64 B on `ESP8266`); the other chips compile the marker to nothing.
- Audit, no change: the ESP8266 images link a single interrupt handler, EspSoftwareSerial's `rxBitISR`; it and everything it calls are in IRAM (OpenTherm, the only other `attachInterrupt` user, is not linked). The Ticker callback runs from the SDK's timer task, not from an interrupt.

### Para testers

- Placas ESP8266 (incluindo o contador HAN): se a Wi-Fi cair, a placa deixa de anunciar o nome na rede (mDNS) até voltar a ligar-se e já não deve reiniciar por «Software Watchdog» nessa altura. O nome `.local` pode demorar até 10 s a voltar depois de uma reconexão.
- Na página da placa, se ela voltar a reiniciar por falha, a linha «falha …» passa a trazer `ph <passo> <ms>`: o passo do ciclo principal em que estava e há quantos ms. Mandem-me essa linha.

### Fixed

- `ESP8266-HAN_RELEASE`: a RAM estática volta a 40 784 B (a 9.267 tinha 41 604 B, +768 B sobre a 9.266). A tabela das entidades LP do Home Assistant passou de literais em RAM para flash (PROGMEM); as entidades, os `uniq_id` e os payloads de discovery são os mesmos. `ESP8266_RELEASE` não muda.

## [9.267] - 2026-12-12

### Fixed

- HAN load profile (diagrama de carga): E-Redes meters that took the newer profile firmware mix 32-bit measurement IDs (9 import, 10 export, 11–14 reactive) with 16-bit ones (20 import, 24 export, 28/32/36/40 reactive, 45–48 voltage). The reader asked function 0x44 for column index 6 and always joined the answer into four 32-bit numbers, so a 16-bit entry came out as two columns glued together. It now reads register 0x0080 once (the fourteen configured IDs) and each column at that ID's width. Index 0 — every configured column, DEF-C44-509 — is the request; a meter that refuses it with exception 0x82 is asked through index 6, the previous request. The clock and the AMR byte are still published when the map was not read; the values are not. The odd byte count of a 0x44 answer no longer drops the last column. MQTT keys are `lpDate`, `lpGmt`, `lpAmr`, `lpImport`, `lpExport`, `lpReactiveRi` / `Rc` / `RiNeg` / `RcNeg`, `lpVoltage` (+ L1–L3) and `lpIds`. Home Assistant discovery uses the `LP` prefix, Wh (varh for reactive, V for voltage) and `measurement` without `device_class: energy`, which is not valid for an interval. The old `dtp` / `paei` / `prerc` / `preri` / `paee` entities are removed. Totalizer kWh counters are unchanged. `ESP8266-HAN_RELEASE` links at 41,604 B static RAM (limit 50,000; .data 1,644 + .rodata 9,152 + .bss 30,808) and 750,657 B flash.

### Para testers

- No contador E-Redes, o diagrama de carga passa a aparecer com o prefixo LP, em Wh, sem misturar dois valores de 16 bits, e no Home Assistant as entidades antigas são substituídas pelas LP; a energia total (kWh) não muda.

## [9.266] - 2026-12-12

### Fixed

- ESP32-C3 HAN (`ESP32C3_HAN`, FW 9.265): saving Sistema → Rede failed with `Um dos pinos não é válido nesta placa` (`INVALID_PIN`). The meter UART is GPIO21 (RX) and GPIO7 (TX). The template stored the older classic names GPIO14/13, GET `/config` echoed that array, and the panel sends the whole configuration back, so the fixed-pin check rejected every save. New meters are stored as the pair the driver opens. An existing device whose stored pair was left unchanged is accepted and the stored array is rewritten to GPIO21/7; the meter is not restarted and its UART is not reopened. A real attempt to move those pins is still refused. `ESP32C3_HAN` stays on the classic pin table: the XIAO table (`-D ESP32C3`) reserves GPIO7 as I2C SCL and would reject the meter's TX. GPIO7 and GPIO21 were already usable on the table this board uses.

### Para testers

- No contador ESP32-C3, gravar Sistema → Rede (Wi-Fi ou MQTT local) deixa de falhar com «Um dos pinos não é válido nesta placa», e o contador não reinicia.

## [9.265] - 2026-12-12

### Fixed

- Deye three-phase, house load (regression from 9.262 / #187): the house load was taken from the UPS registers (0x0280..0x0283), which are only the backup-port circuits. On the house SUN-10K they read 20-38 W all week while the house drew 0.3-6 kW, so the OnOfre «Casa ao vivo» card and the Home Assistant `load_power` showed ~50 W with the house at 2.5 kW (after the bridge updated to 9.262+). The load is now the inverter AC output plus the grid CT (positive = buying, negative = selling), floored at the UPS load and never negative; the per-phase load follows the same rule, and with the inverter and the CT both at 0 it falls back to the UPS total, its phase sum, then the old 0x028D register. A week of hourly means from the real inverter: inverter + CT and the 9.247 `load_power` agree within ~1 %. Wi-Fi (Solarman) and BLE bridges share the decoder. Tests: `tools/test_solarman_v5.cpp`, `tools/test_deye_ble.cpp`.

### Para testers

- Inversor Deye trifásico: a carga da casa volta a ser a saída do inversor mais a rede, e deixa de aparecer a ~50 W com a casa a gastar kW.

## [9.264] - 2026-12-12

### Fixed

- Local panel, «Nova função»: an actuator could only be created virtual. The form offered one pin, which for lights, sockets, covers, gates and valves is the input, and `prepareVirtualSwitch()` always built `typeControl = VIRTUAL` with no outputs; a function card showed «SAÍDAS (relé)» only for outputs it already had, so a relay could not be added afterwards either (reported on an ESP8266 «espelhowc», 9.263, after a predefined light was deleted and created again). The form now has «SAÍDA (relé)» selectors for every actuator (two for a cover: down, up, the order `prepareCover()` uses), «Nenhuma (virtual)» first and by default, only the pins this board can drive (`outInPins`), busy pins named as for the input; the input is labelled «ENTRADA (botão)» («ENTRADA (sensor)» for a gate). POST `/features` takes optional `output1`/`output2`: without them nothing changes (virtual, live at once); with them `prepareNewActuator()` (was `prepareVirtualSwitch()`) checks them (`include/FeatureOutputs.h`: a pin this board can drive, not in use, not an input of the feature, two different ones for a cover; result codes 2, 4 and 5 as for the inputs) and builds the actuator as the templates do (`GPIO_OUTPUT`, id from the first output), then the device restarts (`restartRequired` in the reply), so GPIOs, MQTT and cloud topics and the Home Assistant entity come up through the boot path a template light uses.
- Function cards: every actuator shows «SAÍDAS (relé)», with «Nenhuma» and the valid pins, also when it has none. A `/config` save may now take an actuator's outputs from none to the relays it needs, or back to none; any other change of count is still `PIN_COUNT_MISMATCH`. Changed outputs switch `typeControl` (`GPIO_OUTPUT` / `VIRTUAL`) and, as before for any output change, restart the device; a relay feature made virtual is removed from Home Assistant discovery. Unchanged outputs leave the control type alone.
- Backup restore accepted a gate only in the template's shape (two inputs, two outputs); a gate made in the panel (one input, and one output or none) is accepted too.
- Static RAM `ESP8266_RELEASE` 40,680 → 40,680 B; flash 794,921 → 797,209 B, most of it the panel; `ESP8266-HAN_RELEASE` unchanged (40,836 B). Host test `tools/test_feature_outputs.cpp` and source contracts in `tools/test_feature_outputs.py`.

### Para testers

- No painel local da placa, em «Nova função», as luzes, tomadas, estores, portões e válvulas têm agora «SAÍDA (relé)»: escolham o relé que a função comanda. O pino de cima passa a chamar-se «ENTRADA (botão)».
- Deixando «Nenhuma (virtual)», a função fica como até aqui: só o botão, sem relé.
- Um estore com relés precisa das duas saídas (descer e subir).
- Ao criar uma função com relé, a placa reinicia; ao fim de uns segundos a função aparece nas apps e no Home Assistant, como uma das predefinições.
- Numa função que já existe, o bloco «SAÍDAS (relé)» aparece sempre: escolham um relé e gravem para ela passar a comandá-lo, ou escolham «Nenhuma» para voltar a ser virtual. Em ambos os casos a placa reinicia ao gravar.
- Testem também que uma função virtual que já tinham continua a funcionar como antes.

## [9.263] - 2026-12-12

### Fixed

- ESP8266 (`ESP8266`, `ESP8266-HAN`): the board joined its SSID by name only and kept the first access point that answered, however weak, as the ESP32 did before 9.261. It now uses the ESP32's JustWifi path: before every join, the reconnects included, JustWifi's own scan (asynchronous, hidden SSIDs included) finds the strongest BSSID of the saved SSID and joins it on its channel; an SSID the scan did not see, or a failed join to the chosen BSSID, ends in one join by SSID only, as before. The device log names the chosen AP and the runner-up (`wifi escolhido … (melhor de N)`, `wifi seguinte …`). The scan-join state (the saved network, the last pick, the plain-join step) moves to the heap, allocated by the first `reloadWiFiConfig()`; if that allocation fails the board joins by SSID only. Four Wi-Fi log formats move to flash. Static RAM `ESP8266_RELEASE` 40,704 → 40,680 B, `ESP8266-HAN_RELEASE` 40,876 → 40,836 B. ESP32 behaviour unchanged. Source contracts in `tools/test_wifi_strongest_ap.py`.

### Para testers

- Placas ESP8266: tal como as ESP32 desde a 9.261, antes de cada ligação a placa procura os pontos de acesso da sua rede e liga-se ao de sinal mais forte.
- Se a rede estiver escondida, ou se a ligação ao ponto de acesso escolhido falhar, a placa liga-se só pelo nome da rede, como antes.

## [9.262] - 2026-12-12

### Fixed

- Water meter (LDC1612): the apps showed water running only from the second litre of a draw, six to twelve seconds after the tap opened at 10 L/min, so a hand wash appeared once the tap was already shut. The flow came from the gap between two rising crossings, a whole litre apart, and the first litre of a draw was timed against the previous draw (hours, so 0.0). Both crossings are now timed (`Sensor::noteWaterEdge`): the first figure comes after half a turn and is published by the falling crossing that produces it; from the third crossing on the gap spans a whole turn again, so uneven halves do not make the reading alternate. Figures above 60 L/min are dropped. The litre count is unchanged (rising crossings only, same 1.2 s gate).
- Water meter: the flow went back to 0 a fixed 20 s after the last turn. It now follows the pace: three half-turns at the last measured rate, between 6 and 20 s (about 9 s at 10 L/min). The next draw starts its timing afresh.
- Host test `tools/test_water_flow_edges.py` compiles `noteWaterEdge` from the source as written.
- ESP32-C6 boards set up over Bluetooth with the core's own BLE host (Unit C6L, EasyHAN B5): an iPhone found the board but could never connect («Não foi possível ligar ao OnOfre»). The board advertised under its public MAC; an iPhone that had once bonded with that MAC (an earlier image on the same board) started link encryption right after connecting, the board had no key for it, and iOS dropped the link (HCI 0x13) before any GATT request. Serial trace of three attempts: connect, `ENC_CHANGE` failed, disconnect, all within a second, no ATT traffic. Provisioning now advertises under a static random address derived from the chip (BT MAC reversed, first byte XOR 0x5A, two top bits set — the scheme the Deye 8 MB build already uses), so no phone holds a bond for it; provisioning never bonds, so it stays that way. The precompiled `network_provisioning` has no `set_random_addr()`, so `src/BleProvAddress.cpp` fills `protocomm_ble_config_t.ble_addr` through `-Wl,--wrap=protocomm_ble_start` (new `[core_ble_prov]` flags in `ESP32C6_UNITC6L_WATER` and `ESP32C6_EASYHAN_RELEASE`). Checked on a Unit C6L with the iPhone that failed before: it connected, sent the network and the board joined it. Deye 8 MB (NimBLE-Arduino, own protocomm copy) and C3 HAN unchanged.
- `ESP32C6_UNITC6L_WATER_DEBUG` traces the provisioning link (`ONOFRE_BLE_PROV_DEBUG`: GAP events with the peer and own address, every ATT request), now also on the core's NimBLE host; the trace stops itself when the BLE host is not running (a provisioned board), where it used to fault.
- Deye three-phase (Solarman, #187): the house load is read from the UPS registers the Home Assistant profile uses (total 0x0283, else the signed sum of 0x0280..0x0282, else the old 0x028D), and the per-phase load on the inverter screen follows the same source. On the house SUN-10K the old 0x028D read 0 W with the house drawing 1.04 kW, so the cloud got `load = 0`. `deyeGridStop` now decides from the grid relay (0x0228 bit 2) and overvoltage (≥ 253 V on a phase) when the status was read, instead of `grid == 0 && load == 0`, which was a false «grid stopped» under zero export. Read blocks unchanged.

### Para testers

- Unit C6L e EasyHAN B5: o iPhone encontrava a placa mas não conseguia ligar quando já tinha estado ligado a outra imagem na mesma placa. Agora a placa usa um endereço Bluetooth próprio para a configuração e liga à primeira.
- Inversor Deye trifásico: a carga da casa passa a vir dos mesmos registos que o Home Assistant usa; antes podia aparecer a 0 W com a casa a consumir.
- Inversor Deye trifásico: deixa de aparecer «rede parada» só porque a casa não está a injetar nem a comprar à rede.
- Contador de água: as apps passam a mostrar a água a correr cerca de meio litro depois de abrir a torneira (uns 3 s a 10 L/min), e não só ao fim do segundo litro.
- Ao fechar a torneira, a água deixa de aparecer a correr ao fim de uns 9 s (antes eram sempre 20 s). A contagem dos litros não muda.

## [9.261] - 2026-12-12

### Fixed

- ESP32 family (classic, 4 MB, C3, C6, SP803E): the 9.260 fix for the strongest access point did not work on a real board. An SP803E on 9.260 restarted and again joined an AP on channel 1 at −75 dBm while another AP of the same SSID gave it −54 dBm on channel 6. 9.260 only set `WIFI_ALL_CHANNEL_SCAN` + `WIFI_CONNECT_AP_BY_SIGNAL` in the station config and left the pick to the closed Wi-Fi driver; the core sources show the setting does reach `wifi_config_t` on every path (Arduino 2.0.11 `WiFiSTA.cpp` copies the static `_scanMethod` in `begin()`, 3.3.11 `STA.cpp` the member in `connect()`, the no-argument `begin()` and the auto-reconnect reuse the stored config), so what the driver does with it is not something the firmware can see or trust. Every station join now names its AP: a scan of our own, the strongest BSSID of the SSID (`include/ApChoice.h`, host test `tools/test_ap_choice.cpp`), and a join to that BSSID on its channel. JustWifi builds use JustWifi's scan mode, which scans before every join (without blocking the loop) and calls `WiFi.begin(ssid, pass, channel, bssid)`; its two dead ends, an SSID the scan did not see (a hidden network) and a failed join to the chosen BSSID, now end in one join by SSID only instead of the setup AP. Bluetooth-provisioned builds scan at boot (blocking, before WiFiProv's join) and pin the station config in RAM only (`WIFI_STORAGE_RAM`; flash keeps the SSID-only config, so an older image after a rollback inherits no pin); after that `loopStationJoin()` makes every join, after an async scan directed at the SSID (a hidden network answers), with the core's auto-reconnect off, and falls back to SSID only when the BSSID join fails. The device log says what was picked: `wifi escolhido <BSSID> chN <rssi>dBm (melhor de N)` and `wifi seguinte <BSSID> chN <rssi>dBm`, or `wifi <ssid> nao visto no scan: liga sem bssid`; the Bluetooth builds now also log `wifi ligado …` and `wifi desligado`. ESP8266 unchanged (static RAM 40,704 B, as 9.260). Source contracts in `tools/test_wifi_strongest_ap.py`.

### Para testers

- A correção do Wi-Fi da 9.260 não resultou: uma placa ESP32 voltou a ligar-se a um ponto de acesso distante, com sinal fraco, tendo outro muito mais perto.
- Agora, antes de cada ligação, a placa procura os pontos de acesso da sua rede e liga-se ao de sinal mais forte, também depois de uma quebra de ligação.
- Se a rede estiver escondida, ou se a ligação ao ponto de acesso escolhido falhar, a placa liga-se só pelo nome da rede, como antes.
- O registo da placa passa a dizer que ponto de acesso foi escolhido, com o canal e o sinal, e qual era o segundo melhor.
- Vale para todas as placas ESP32: ESP32, 4 MB, SP803E, C3, Rega C6, Deye 8 MB, EasyHAN C6 e Unit C6L.
- As placas ESP8266 ficam iguais.

## [9.260] - 2026-12-12

### Added

- M5Stack Unit C6L (Stamp C6LoRa: ESP32-C6, 16 MB of flash, SX1262 LoRa radio) as a water meter over Wi-Fi: env `ESP32C6_UNITC6L_WATER` (and `ESP32C6_UNITC6L_WATER_DEBUG`, with the logs on USB), OTA variant `ESP32-C6-UNITC6L`, its own partition table (`partitions_custom_c6_unitc6l.csv`, two 4 MB slots). The LDC1612 goes on the Grove port (GPIO5 SDA, GPIO4 SCL), which are the only pins the panel offers. Flavor: `FEATURES_EXPLICIT` with `WITH_WATER_METER` only (no KNX library linked), Wi-Fi set up over Bluetooth (advertised as `ONOFRE<chipId>`, as the apps look for), and a fresh board comes up as a water meter (`WATER_METER_MODE`). Image 1,980,510 B of a 4,194,304 B slot. The LoRa radio is not used yet: at boot it is reset and put into cold sleep with its LNA and antenna switch unpowered (`include/UnitC6L.h`, host test `tools/test_unit_c6l.cpp`). The LoRa link (fallback when Wi-Fi fails) is a later release. No other build changes.
- Unit C6L display (0.66" SSD1306, 64x48, SPI, set up as M5GFX does for this board): the Wi-Fi signal (four bars and «-67 dBm», or «sem Wi-Fi»), the total in litres in double height («438940 L», or «—» when the LDC1612 has given no reading in the last 5 s) and, while water runs, the flow («12.5 L/min»). Redrawn every 2 s from the sensor loop, never waiting; dims after a minute with nothing changing. Text and pixels in `include/UnitC6LScreen.h`, host test `tools/test_unit_c6l_screen.cpp`.

### Fixed

- ESP32 boards set up over Bluetooth (WiFiProv: EasyHAN B5, Deye 8 MB, C3 HAN, Unit C6L), first boot: the board advertised with an empty Bluetooth name, so the apps, which look for `ONOFRE`, could not find it. `ConfigOnofre::init()` (the path with no stored configuration) now sets `provisionId` to `ONOFRE<chipId>`, as `load()` already did.
- Every board, first boot on a blank file system (a new board, or a new partition table): LittleFS was formatted but not mounted again, so nothing could be saved until the next restart («Failed to store configuration atomically»), the Wi-Fi received over Bluetooth included. `startFileSystem()` now mounts it after formatting.
- ESP32 family (classic, 4 MB, C3, C6, SP803E): after a restart or a dropped link the board joined the first access point of its SSID the driver found sweeping up from channel 1, not the strongest (a board on channel 1 at −76 dBm with a much closer AP on channel 6). The core's default station scan is `WIFI_FAST_SCAN`, which stops at the first SSID match, so its sort by signal never ran; JustWifi joins with `WiFi.begin(ssid, pass)` and no BSSID, and WiFiProv with the stored config. Every station join now uses `WIFI_ALL_CHANNEL_SCAN` + `WIFI_CONNECT_AP_BY_SIGNAL`: JustWifi builds through `setStationScanStrongest(true)` in `reloadWiFiConfig()` (static members of the core, kept for every later `WiFi.begin`), Bluetooth-provisioned builds (`ESP32C3_HAN`, `ESP32C6_DEYE_8M`, `ESP32C6_EASYHAN_RELEASE`, `ESP32C6_UNITC6L_WATER`) by rewriting the stored station config once before `WiFiProv.beginProvision()` (also dropping a stored BSSID). The full sweep adds about 1–2 s per join and no RAM. JustWifi's own scan mode was not used: it cannot match a hidden SSID and would open the setup AP instead. The setup API's trial join keeps the fast scan with its channel/BSSID hint, so the soft AP the app is on is not taken off its channel. ESP8266 unchanged: SDK 2.2.x has no all-channel option (`all_channel_scan` needs NONOS SDK ≥ 3.0.2). The device log line `wifi ligado <ssid> chN <rssi>dBm ip <ip>` gains ` bssid <AA:BB:…>` at the end; its format moves to flash. Source contracts in `tools/test_wifi_strongest_ap.py`.

### Removed

- ESP32-C6 water-meter images `ESP32C6_WATER` / `ESP32C6_WATER_DEBUG` (generic C6, OTA variant `ESP32-C6-GENERIC`) and `ESP32C6_NANO_WATER` / `ESP32C6_NANO_WATER_DEBUG` (M5Stack NanoC6, `ESP32-C6-NANO`): no longer built nor published. The NanoC6 was too weak for the water meter, which moves to the M5Stack Unit C6L. What the C6 envs inherited from `env:ESP32C6_WATER` is now the non-buildable section `[ESP32_C6]`, holding exactly the same settings: `ESP32C6_DEYE_8M`, `ESP32C6_EASYHAN_RELEASE` and `ESP32C6_DEYE_BLE_BENCH` resolve to the same configuration as before (only `extends` changes). The OnOfre Rega (`ESP32C6_IRRIGATION`, variant `ESP32-C6`, with the irrigation scheduler) is unchanged. The USB-only bench env `ESP32C6_NANO_TOFSENSE_DEBUG` now extends `[ESP32_C6]`, keeps the NanoC6 Grove pins (`ONOFRE_I2C_SDA=2`, `ONOFRE_I2C_SCL=1`) and drops the `ESP32-C6-NANO` variant. A board already running one of the removed images gets no further updates.

### Para testers

- As placas que se configuram por Bluetooth passam a aparecer na app com o nome certo e a gravar o Wi-Fi logo no primeiro arranque.
- Até aqui, uma placa acabada de gravar podia não aparecer na app ou esquecer o Wi-Fi até ser reiniciada.
- Placa nova: o contador de água passa a ser a M5Stack Unit C6L, com o sensor na ficha Grove e o Wi-Fi configurado pela app.
- O ecrã da Unit C6L mostra o sinal do Wi-Fi, o total em litros e, com a água a correr, o caudal; sem leitura do sensor mostra «—».
- O ecrã baixa o brilho ao fim de um minuto sem mudanças.
- O rádio LoRa da Unit C6L ainda fica desligado.
- As imagens do contador de água NanoC6 e ESP32-C6 genérico deixam de ser publicadas.
- Depois de reiniciar, as placas ESP32 ligam-se ao ponto de acesso com melhor sinal, em vez do primeiro que encontram.
- A Rega C6, as pontes Deye de 8 MB e o EasyHAN B5 ficam iguais, além das correções de arranque e de Wi-Fi acima.

## [9.259] - 2026-12-11

### Changed

- ESP8266 static RAM: `ESP8266_RELEASE` 45,680 → 40,736 B (−4,944; 9,264 B headroom, −7,192 since 9.258 with the KNX change below), `ESP8266-HAN_RELEASE` 44,456 → 40,908 B (−3,548), with no change in behaviour or in any JSON or MQTT payload. The keys and texts of the Home Assistant discovery (−1,580 B), of `GET /config`, the backup, the restore and the stored file (−416 B), and of the web server and CloudIO replies, routes and log lines (−1,348 B; new `deviceLogP()`) are read from flash; our AsyncWebServer fork keeps its HTTP reason phrases in flash (pinned `dd6ac1c`, −636 B); the six device-wide topics are built when used instead of held in 128-byte fields (−964 B). New host test `tools/test_payload_golden.py` builds the real payload code on the host and compares `GET /config` (panel and cloud), the backup, the stored file, a staged restore, the Home Assistant discovery and the device topics byte for byte with output captured from master; `tools/test_async_web_reason.py` checks the status phrases. Source contracts read flash literals through `tools/firmware_source.py`.

### Fixed

- KNX: a 4th actuator with a KNX address was silently deaf. The KNX library (our fork `brunohorta82/esp-knx-ip`, now pinned at `461e01e`) kept 10 group-address bindings and every KNX feature took three (a/l/m, a/l/0, a/0/0), repeats included. The library now returns the existing binding for a repeated address, so features on the same line or area share them; the table is sized with `-D MAX_CALLBACK_ASSIGNMENTS=48` for 16 KNX features with distinct areas and lines (`include/KnxBindings.h`, `kMaxFeatures`), 4 bytes a slot instead of 6; a telegram to a shared address calls the callback once instead of once per feature. A feature that still does not fit writes a line to the device log and gets `knxFull: true` in `GET /config` (panel only, absent otherwise), and the panel says so under its KNX address. Also fixed in the library: reusing a freed slot returned the wrong id, and `callback_unassign()` checked the wrong table. Stored configurations are unchanged. The library tables the firmware never uses (callbacks beyond the one it registers, configs, feedbacks, own config space) go to their minimum with `-D MAX_CALLBACKS=1 -D MAX_CONFIGS=1 -D MAX_FEEDBACKS=1 -D MAX_CONFIG_SPACE=0x10` (the library never loads them from EEPROM). Static RAM `ESP8266_RELEASE` 47,928 → 45,680 B (−2,248: +208 for the larger binding table and its log line, −2,456 for the unused tables); `ESP8266-HAN_RELEASE` has no KNX and is unchanged. Host test `tools/test_knx_bindings.py` builds the pinned library with 4+ features, repeats and a full table.

### Para testers

- KNX: as placas com 4 ou mais funções com endereço KNX passam a funcionar todas; antes as últimas ficavam surdas ao bus.
- Cada placa tem agora lugar para 16 funções KNX, cada uma com o seu endereço.
- Se a tabela KNX encher, o painel avisa por baixo do endereço KNX da função que ficou de fora e o registo da placa diz qual foi.
- ESP8266: a placa fica com cerca de 7 KB de memória livre a mais, por isso deve ficar mais estável com muitas funções, Home Assistant e cloud ligados.
- Não muda nada no que a placa envia ao Home Assistant e à cloud, nem no painel, na cópia de segurança e no restauro.
- Se alguma entidade ou campo aparecer diferente depois de atualizar, é um erro a reportar.

## [9.258] - 2026-12-11

### Added

- Local panel, MQTT card: «Procurar servidores» finds the MQTT brokers on the device's network. `POST /mqtt/discover` starts a search (`?sweep=1` adds a sweep) and `GET /mqtt/discover` reads its state (`state` idle/searching/done/offline, `step`, `progress`, `canSweep`, `sweep`, `brokers[]` with `host`, `port`, `name`, `via` and `auth` anonymous/password); both authorized like every other panel route. The search asks mDNS for `_mqtt._tcp`, then for `_home-assistant._tcp` and tries port 1883 on every Home Assistant found (where Mosquitto usually runs), and on request (ESP32 family only) tries port 1883 on every address of the device's own /24 (a wider subnet is cut to the device's /24), eight connections at a time, about ten seconds. Every candidate must answer an MQTT 3.1.1 CONNECT (client id `onofre-find`, no credentials) with a CONNACK to be listed; CONNACK 0 is shown as «sem palavra-passe», a refusal as «pede utilizador». Picking a broker fills the server and port; nothing is saved by the search. ESP32 family: its own task (`MQTT-Find`, 6 KB stack, ended with the search); ESP8266: one bounded step per `loop()` pass (an mDNS query up to 1 s, a probe under 1.6 s), no sweep, and the result list (240 B) is allocated only on the first search. Pure logic in `include/MqttBrokerProbe.h`, host test `tools/test_mqtt_broker_probe.cpp` (+ `.py` with the source contracts).
- BTF SP803E (`ESP32_SP803E_RELEASE`, #209): the strip is created on first boot. New template `LED_STRIP_BOARD` (id 11, appended) builds the strip on `LED_STRIP_PIN` (GPIO16) as WS2812B, 60 LEDs, GRB, brightness 255, keeping a strip already in `/led.json`; with `-D LED_STRIP_MODE` the setup portal asks only for Wi-Fi and name. An SP803E set up on 9.250-9.253 with no template and no features gets the strip at boot; one with any feature stays as it is. Template ids go through `templateAvailable()`. `/led.json` gains `sd` (setup done; absent = true), `/config` gains `ledSetupDone` and `/ledstate` `setupDone`. Panel: «Configura a tua fita» wizard (type, LED count, colour order, current limit) while `ledSetupDone` is false, and a «Fita LED» template where the build has `ledStripPin`.

### Fixed

- LED strip (#209): a preset slot can be emptied. A JSON command `{"clearPreset": N}` (1–8, on the cloud topic and on `onofre/<chip>/led/set`) marks the slot free, puts its name back to «Preset N» with the factory look of a free slot, forgets it as the active slot (`ps` 0) and as the boot preset, saves `/led_presets.json` and republishes the state, where the slot now reads `""` in `presets[]`. Out-of-range slots are ignored. Until now a slot could only be overwritten; only a factory reset freed it.
- LED strip (#209): `{"ledCount": N}` is taken as `{"leds": N}` (1–600, segments refitted, `/led.json` saved), the name the apps use for the strip length.
- LED strip (#209): on and off from the iOS app. The strip now takes the apps' numeric dialect as a bare payload, as every other light on firmware 9.0 and later does: `100` on, `0` off, `102` toggle (spaces around it ignored), on the cloud topic and on `onofre/<chip>/led/set`. It took only `ON`/`OFF` and JSON, and `100`/`0` parsed as JSON numbers with no keys, so a tap did nothing. `ON`/`OFF` and `{"state":...}` are unchanged.

### Para testers

- Na placa BTF SP803E, a fita passa a ser criada logo no primeiro arranque: a configuração inicial só pede o Wi-Fi e o nome.
- Depois aparece o assistente «Configura a tua fita», para escolher o tipo de fita, o número de LEDs, a ordem das cores e o limite de corrente.
- No painel da placa, no cartão «MQTT local», há um botão «Procurar servidores»: encontra o servidor MQTT da casa sem teres de escrever o endereço.
- Encontra os servidores que se anunciam na rede e o MQTT que corre na mesma máquina do Home Assistant.
- Se não encontrar nada, nas placas ESP32 aparece «Procurar em toda a rede», que experimenta todos os endereços e demora uns dez segundos.
- Tocar num servidor da lista só preenche o endereço e a porta: falta meter o utilizador e a palavra-passe (quando pede) e carregar em Guardar.

## [9.257] - 2026-12-11

### Changed

- The irrigation scheduler now exists only on the OnOfre Rega (`ESP32C6_IRRIGATION`, OTA variant `ESP32-C6`, and its debug env). It is opt-in in `include/Features.h` (`-D WITH_IRRIGATION`; `NO_IRRIGATION` is refused) and leaves every other image: the generic ESP8266, the ESP32 (8 MB, 4M, SP803E), the C3 and the other C6 images (ESP8266-HAN already had none). Garden valves and the rain sensor stay where their drivers are, as plain relays and sensors. A stored schedule is kept untouched on those images: never rewritten, carried in `GET /config` and the backup as stored, shown read-only in the panel as unavailable in this version, and run again on an image that has the scheduler; the valve interlock keeps the stored «zones at once» limit. Home Assistant loses the scheduler's entities there (running, stop, zones at once, one button per programme); each valve's closing-time sensor stays.
- `ESP8266_RELEASE` (and `ESP8266_TEST`/`ESP8266_DEBUG`), OTA variant `ESP8266`, no longer carries the HAN reader or the PZEM's OLED display (nor the SSD1306/Adafruit GFX libraries); it is now `FEATURES_EXPLICIT`, naming every other module it had. HAN boards use the `ESP8266-HAN` image. A HAN meter stored on a generic ESP8266 is kept as unsupported (#194); none is configured in production. Image 824,560 → 788,608 B (−35,952), static RAM 49,632 → 47,960 B (−1,672; 2,040 B headroom).
- `tools/check_flavor_symbols.py` checks the generic ESP8266 for HAN, OLED and irrigation-scheduler symbols, every ESP32-family image but the Rega for scheduler symbols, and that the Rega has them; the firmware size workflow runs it after every build (C6 included). New host test `tools/test_irrigation_kept.py`.

### Fixed

- ESP32 family, over-the-air update (local panel «Procurar atualização» / «Atualizar para a …», `/auto-update`, and the cloud's `UPDATE`): a board could stall after writing the new image and stay unreachable until its power was cut (a thermostat with `DEYE_SOLARMAN`, SHT4x, LTR303 and the ESP-NOW boiler link did so on 9.249 → 9.255 and again on 9.255 → 9.256). Before the download the firmware now also closes the local and cloud MQTT connections, holds the Deye Solarman and Deye BLE readers (new polls refused, one in flight given up to 8 s) and takes ESP-NOW down; `loop()` runs under the task watchdog with a panic for the whole update (90 s between progress callbacks, `include/OtaWatchdog.h`), the TLS handshake is capped at 30 s, and `HTTPUpdate` no longer restarts by itself: the firmware restarts with a restart report («atualizacao concluida» / «atualizacao falhou») under a 10 s watchdog deadline. Every outcome ends in a restart, a failure with its reason journaled for the panel as on the ESP8266; a reset in the middle comes back as «Atualização interrompida: o equipamento reiniciou a meio». ESP8266 path unchanged. Host test `tools/test_ota_esp32_recovery.py`.
- Local panel, Sistema › Firmware: removed the note saying «Procurar atualização» installs an official firmware without the LED strip. It was shown to every board, strip or not, and the official ESP32 images carry the strip.

### Para testers

- A partir desta versão, num ESP32, «Atualizar para a…» acaba com a placa a reiniciar sozinha na versão nova, mesmo com Deye, sensores e termostato ESP-NOW; deixa de ser preciso desligá-la da corrente.
- As placas que ainda estão numa versão anterior podem encravar mais uma vez nesta atualização; desligar e voltar a ligar termina-a, já com a versão nova instalada.
- Se a atualização falhar, a placa reinicia na versão que tinha e o painel mostra o motivo; se encravar a meio, reinicia sozinha ao fim de um minuto e meio.
- Desapareceu o aviso de que «Procurar atualização» instala um firmware sem a fita LED, que aparecia em todas as placas e não era verdade.
- O agendador de rega passa a existir só na placa OnOfre Rega; nas outras placas as válvulas continuam a funcionar como relés.
- Os programas de rega já guardados ficam na placa e aparecem no painel como indisponíveis nesta versão; voltam a correr numa placa Rega.
- A imagem normal do ESP8266 deixa de ter o ecrã OLED do PZEM.
- A imagem normal do ESP8266 deixa de ter o leitor HAN; as placas HAN usam a imagem HAN do ESP8266.
- Quem tiver um contador HAN numa placa com a imagem normal deve instalar a imagem HAN em «Atualizar por ficheiro» (Sistema › Firmware).

## [9.256] - 2026-12-11

### Added

- LD2410 and LD2412 presence radars: their own tuning from the device's local panel. At start-up (and after every write) the firmware reads the radar's configuration (LD2410 0x61; LD2412 0x11/0x12/0x13/0x14) and `GET /config` shows it read-only to the panel as `radarReported` (`read`, `gates`, `gateCm`, `maxMovingGate`, `maxStillGate`, `idle`, `move[]`, `still[]`). New optional feature fields, all additive and all «leave the radar alone» when absent: `radarMaxGate` (maximum range as a gate; 0.75 m per gate on the LD2410, 2-8; the LD2412's own resolution, 3-14), `radarIdle` (seconds without presence, 0-65535), `radarPreset` (LD2410 only: `normal` = factory thresholds, `sensitive` = −5, `outdoor` = +10 on gates 6-8) and `radarAdvanced` with `radarMove[]`/`radarStill[]` (per-gate thresholds). The radar is written only when it could be read and only where it differs (LD2410: one 0x60 and one 0x64 per changed gate; LD2412: 0x02/0x03/0x04), each exchange between enable-config and end-config, so its flash is not rewritten on every boot; a save applies at once. A configuration without the fields leaves the radar exactly as before. Panel and backup only: the cloud payload does not carry the fields. ESP32 only; the ESP8266 image does not change. Pure logic in `include/Ld24Config.h`, host test `tools/test_ld24_config.cpp`. Static RAM unchanged on every image; flash +6.1 KB (`ESP32_RELEASE`), +7.1 KB (`ESP32_4M_RELEASE`), +7.7 KB (`ESP32C3_LED_RELEASE`), +10.0 KB (`ESP32C6_WATER`), +1.2 KB (`ESP8266_RELEASE`, panel only).

### Fixed

- LD2410: `radar.begin()` was read the wrong way round, logging «Ld2410 error» when the radar answered (and skipping that pass) and nothing when it did not.

### Para testers

- No painel local da placa, os radares de presença LD2410 e LD2412 passam a ter «Alcance máximo», escolhido em metros, e «Tempo sem presença», em segundos.
- No LD2410 há também «Sensibilidade» com três escolhas: Normal (a de fábrica), Sensível e Exterior, esta para radares ao ar livre que disparam sozinhos ao fundo do alcance.
- Em «Avançado» dá para afinar o limiar de cada zona de distância, separado para movimento e para presença parada.
- As placas que já existem ficam exatamente como estão: tudo começa em «Não mexer» e o radar só muda quando se altera um valor e se grava.
- A placa lê a configuração do radar ao arrancar e mostra-a por baixo dos campos; ao gravar, só escreve o que for diferente e aplica logo.

## [9.255] - 2026-12-11

### Fixed

- LTR303 illuminance sensor: `lux` now reports real lux; it used to read about 96 times too low. The sensor was set to 48X gain and then put back to 1X by the library's power-up write, and its 50 ms integration time was divided as if 100 ms; the channel ratio was an integer division (always 0) and the second datasheet formula had the wrong sign. The calculation now lives in `include/Ltr303Lux.h` (LTR-303ALS-01 datasheet, Appendix A) and the LTR303 library is no longer a dependency. The gain now follows the light (1X to 96X, one step per sample, 100 ms integration, up to about 64k lux); a saturated sample is not published. The payload keeps its keys: `gain` (the ALS_CONTR gain code, now changing with the light), `ch0` and `ch1` (raw counts) and `lux`. ESP8266 static RAM −48 B.

### Para testers

- O sensor de iluminação (LTR303) passa a indicar os lux reais; os valores anteriores eram muito mais baixos do que a luz verdadeira (cerca de 96 vezes).
- As automações e os limites no Home Assistant que usem os lux deste sensor podem precisar de ser ajustados aos novos valores.

## [9.254] - 2026-12-11

### Changed

- `ESP8266-HAN_RELEASE` (and `ESP8266-HAN_DEBUG`), OTA variant `ESP8266-HAN`, now carries the base and the HAN meter reader only: no relays, switches, covers, gate or valves and their buttons, no KNX, PZEM, DHT/DS18B20/HC-SR04/PIR/door/window/rain, SHT4x/LTR303 sensors (the HAN report still reads the board's own SHT4x), irrigation scheduler, OLED, LD24xx, TMF882x, water meter or TOFSense, and none of their libraries. Image 822,272 → 735,792 B; static RAM 49,728 → 44,456 B (headroom 272 → 5,544 B). The modules of an image are now chosen in one place, `include/Features.h`: an env with `-D FEATURES_EXPLICIT` carries only the `-D WITH_<MODULE>` it names, every other env keeps exactly the modules it had (the `NO_<MODULE>` flags still apply there). Every build of the HAN env checks its ELF for symbols of a module it leaves out (`tools/check_flavor_symbols.py`). A stored feature whose module is not in the image (a relay, KNX address or DHT on a board that used the HAN image as a relay board) is kept in the configuration as it was, shown greyed out, and runs again on the `ESP8266` image. `GET /config` gains `modules`, the optional modules of the image (additive); the panel offers only their functions and templates, and hides «Nova função» when there is nothing to add. Other images: code unchanged, +544 B on `ESP8266_RELEASE` for the panel and the `modules` list, static RAM unchanged.

### Removed

- `ESP32C6_DEYE` (OTA variant `ESP32-C6-DEYE`, 4 MB ESP32-C6 Deye bridge) and its partition table `partitions_custom_c6_deye.csv`. Its OTA slot had only 46.8 KiB (2.4 %) of headroom. The Deye bridge keeps `ESP32C6_DEYE_8M` (8 MB, set up from the app over Bluetooth) and the USB-only `ESP32C6_DEYE_BLE_BENCH`. A 4 MB board already running `ESP32-C6-DEYE` gets no further updates and needs a USB flash of the 8 MB image, which means moving to an 8 MB C6.

### Para testers

- A imagem HAN do ESP8266 passa a só ler o contador (e o sensor de temperatura e humidade da própria placa), por isso fica muito mais leve e com mais memória livre.
- Quem usa uma placa HAN para relés, KNX ou sensores deve instalar a imagem normal do ESP8266 em «Atualizar por ficheiro» (painel da placa, Sistema › Firmware); a configuração mantém-se e as funções voltam.
- Até lá, as funções que a imagem HAN não tem ficam guardadas na placa e aparecem a cinzento como indisponíveis; na app deixam de aparecer, com as partilhas e a Alexa, até a placa voltar à imagem normal.
- O painel da placa passa a mostrar só as funções e os modelos que a imagem instalada suporta.

## [9.253] - 2026-12-11

### Changed

- HAN reader (E-Redes meter), follow-up to 9.252 with nikito7's answers. The 1 s between requests is now sourced: E-Redes, «Requisitos dos módulos HAN» (2021), "A frequência de pedidos ao EMI não deve ser superior a 1 por segundo" (cited next to `hanpace::MIN_REQUEST_GAP_MS`). Every HAN build now asks the meter who it is, register 0x0003 (manufacturer and model code), once per boot on the first pass that reads the clock, as one more paced request, never one per pass; a meter that refuses it is not asked again and one that stays silent is asked on three passes at most. A Janz GPRS (codes 0x00650103 and 0x00651103, as in nikito7's Tasmota driver) is then left alone for `hanpace::JANZ_GPRS_ERROR_GAP_MS` (35 000 ms) after any failed request, because its HAN port goes away several times a day; every other meter, and one that could not be identified, keeps the 5000 ms. The payload gains one optional field, `meter` (the model name, or the code in hexadecimal when it is not a listed one), absent until the meter has answered; no existing key changes. The request timeout stays at 2 s (1.5 s is too short for some meters).
- EasyHAN LED: any error now leaves it lit until the next correct answer, a timeout, a bad CRC or any Modbus exception (0x81 and 0x02 included); it used to blink for an exception other than 0x81. The one exception that is not an error is the once-per-boot phase probe on a single-phase meter, which refuses the L2 voltage register by design: that answer blinks.
- ESP8266-HAN static RAM does not grow: the meter's identity is 4 B, paid for by moving the `comm` text to flash.

### Para testers

- Contadores Janz GPRS: depois de um erro de leitura, a placa HAN passa a esperar 35 segundos antes de voltar a perguntar, para o contador não bloquear a porta HAN.
- A placa HAN passa a mostrar qual é o contador que encontrou (campo «meter» nos dados); convém confirmar que o modelo indicado é mesmo o vosso.
- Na EasyHAN, o LED fica aceso depois de qualquer erro e pisca a cada resposta boa do contador.
- Obrigado ao nikito7 pelas explicações sobre os contadores.

## [9.252] - 2026-12-11

### Fixed

- HAN reader (E-Redes meter), every HAN build (ESP8266-HAN, ESP32-C3-HAN and
  the EasyHAN): at least 1 s of silence between consecutive Modbus requests to
  the meter, as E-Redes asks (feedback from nikito7, author of the EasyHAN
  board). A pass used to send its 9 to 12 requests back to back, 50-100 ms
  apart. It is now a non-blocking sequence (`include/HanPace.h`): one request
  per loop call, never sooner than `hanpace::MIN_REQUEST_GAP_MS` (1000 ms)
  after the previous one completed, 5000 ms after one that failed, the pacing
  of nikito7's Tasmota driver. The loop runs free in between (it used to be
  held for the whole pass), the values are published once when the pass ends,
  and the payload is the same: same keys, order and arithmetic, checked against
  the previous reader on the host (`tools/test_han_pace.cpp`). The request
  timeout, the "two misses in a row end the pass" rule, the 8N1/8N2 fallback
  and the EB1/EB3 detection are unchanged, each still one request per step. An
  error is now raised when the pass ends rather than in the middle of it.

### Changed

- A HAN pass now takes about 9 s on a single-phase meter (9 requests) and about
  11 s on a three-phase one (11 requests); it took about 1 s. With the default
  `delayRead` of 5 s a new reading is therefore published about every 10 s
  (single-phase) or 12.5 s (three-phase) instead of every 5 s. A `delayRead`
  longer than a pass is honoured as before.
- EasyHAN LED: a 50 ms blink for every answer received from the meter (per
  request, it was once per pass), lit and left lit when the meter does not
  answer or answers 0x81 (access denied), off again with the next good answer.
- ESP8266-HAN static RAM: 49,736 B (was 49,840). What outlives a pass is 8 B;
  the pass in hand is about 140 B of heap, and the clock error texts moved to flash.

### Para testers

- Placas HAN (contador da E-Redes): a placa passa a esperar 1 segundo entre cada pedido ao contador, como a E-Redes exige; obrigado ao nikito7 pelo aviso.
- Por isso as leituras do contador chegam agora de 10 em 10 segundos, mais ou menos (12,5 num contador trifásico), em vez de 5 em 5.
- Na EasyHAN, o LED pisca a cada resposta do contador e fica aceso quando o contador não responde ou recusa o acesso.
- Quem tem uma placa HAN deve confirmar que as leituras continuam a chegar e que os valores batem certo com os do contador.

## [9.251] - 2026-12-11

### Added

- EasyHAN B5 board by nikito7 (easyhan.pt): new env `ESP32C6_EASYHAN_RELEASE`
  with its own OTA variant `ESP32-C6-EASYHAN` (ESP32-C6-WROOM-1U-N8, 8 MB, two
  3.2 MB slots in `partitions_custom_c6_easyhan.csv`), base + HAN only, Wi-Fi
  set up over Bluetooth. The meter UART (RX 4, TX 5), the MAX3485 driver enable
  (GPIO3) and the LED (GPIO2) come from the build; GPIO2/3 are not offered to
  other functions. With `HAN_METER_AUTODETECT` (this build only) the reader
  tries 8N2 when the meter stays silent on 8N1, and reads a three-phase (EB3)
  meter's voltage, current, power and power factor per phase, published to Home
  Assistant once the meter has said it is three-phase and shown in the panel
  under "Por fase". The other HAN builds read exactly as before.

### Changed

- The LED strip and KNX now build independently: `LED_STRIP` with `NO_KNX`
  compiles (it was an `#error`, because `src/LedStrip.cpp` included and called
  the KNX stack without a guard), and KNX without `LED_STRIP` keeps compiling,
  on ESP32, ESP32-C3 and ESP32-C6. Without KNX the strip keeps its stored KNX
  address (loaded, saved and shown, as an actuator's is) but never touches the
  bus. No change in any released build: every env that has the strip also has
  KNX, and the strip's KNX behaviour there is unchanged.

### Fixed

- A stored feature this build cannot run (a sensor driver left out of the
  image, an actuator on a pin the board does not have, a group written by a
  newer firmware) no longer makes `POST /config` fail for every edit. It is left
  out of the live graph (no pins claimed, nothing started, not announced to Home
  Assistant or the cloud), copied back byte for byte on every save, listed in
  `GET /config` with `unsupported: true`, shown greyed out in the panel, and
  removable through `featuresToRemove`. The same file on a build that has the
  module runs it again with no change. No extra ESP8266 static RAM.
- The device backup (`GET /backup`) now includes those kept features, exactly
  as stored, and `POST /restore` writes them back unchanged instead of refusing
  the whole backup: on a build that has their module they run, on one that does
  not they stay kept (greyed out), by the same test the loader applies. The
  chip-family check of the restore and the panel's variant check (only when the
  variant is known) are unchanged. A backup whose kept features cannot be read
  back from the stored file is refused (507) rather than handed out incomplete.
- ESP8266 with ten-odd features: the panel's full save (`POST /config`) and a
  restore (`POST /restore`) work again. Both bodies were held in RAM and parsed
  before the password was checked, so the unauthenticated first attempt of
  digest authentication kept a whole copy alive while the real request parsed
  its own, which ran out of memory (bare 400; a restore could also restart with
  `abort oom`). The two requests now check the password first, write the body to
  flash as it arrives and parse it from there; the pin plans are freed before
  the save writes, claims point at the plan's id instead of copying it, the
  restore transaction is written one feature at a time, and ESP8266 JSON
  documents grow in 256-byte pools (`ARDUINOJSON_POOL_CAPACITY=32`). On the bench
  board (10 virtual switches) the lowest free heap during a save went from
  3.0 KB (largest block 1.6 KB) to 4.2 KB (3.5 KB) for a request that carries
  its credentials, as a browser's does, and from failing to 2.6 KB (1.8 KB) for
  a client that sends the body twice. Same files on flash, no extra static RAM.
- `GET /config` and `GET /backup` empty their JSON document as soon as its
  text is written, before the reply is sent. With a kept (unsupported) feature
  on top of ten virtual switches, an ESP8266 had under 3 KB left to send the
  configuration and the web library sent it corrupted (a missing piece, or no
  status line at all), so the panel could not load it; now about 7.9 KB are
  free while it is sent.
- A save that fails to write (507) restarts the device straight away, so the
  previous configuration (untouched on flash) is reloaded. In 9.250 the restart
  hung on a `restartRequired` flag in the reply, which the reply did not always
  have the memory to carry, and the device answered "busy" (409) to everything
  until someone rebooted it.

### Para testers

- Nova placa EasyHAN B5 (do nikito7, easyhan.pt) para ler o contador da E-Redes: instala-se pela página /flash/ e, nos contadores trifásicos, mostra os valores de cada fase.
- Num ESP8266 com muitas funções (por exemplo dez interruptores virtuais), guardar a configuração completa no painel volta a funcionar; antes dava erro.
- Recuperar uma cópia de segurança nesse ESP8266 também volta a funcionar; antes dava erro ou a placa reiniciava sem recuperar nada.
- Uma função que esta versão do firmware não suporta fica guardada e aparece a cinzento («Não disponível nesta versão do firmware»); já não impede de guardar as outras alterações.
- A cópia de segurança passa a incluir essas funções guardadas e a recuperação devolve-as tal como estavam; numa versão que as suporte voltam a funcionar, numa que não as suporte ficam a cinzento.
- Com uma dessas funções guardadas, o painel de um ESP8266 volta a carregar a configuração sem erros.
- Se uma gravação falhar, a placa reinicia sozinha com a configuração anterior; já não fica «ocupada» até alguém a desligar.

## [9.250] - 2026-12-11

### Added

- BTF-Lighting SP803E (WLED-ESP32) support, phase 1: new env
  `ESP32_SP803E_RELEASE` with its own OTA variant `ESP32-SP803E` (added to
  `.github/workflows/firmware-ota.yml`, so the cloud serves it only to this
  board). Same 4 MB layout as `ESP32_4M` (two 1.75 MB slots).
  - The strip's data pin comes from the build (`-D LED_STRIP_PIN=16`) and is
    accepted for the LED strip only: it is not added to the general output pin
    list, so relays, covers and sensors still cannot claim GPIO16. The new-
    function form lists it first, and preselects it, only while "Fita LED" is
    the chosen function (`GET /config` reports it as `ledStripPin`).
  - The board's key on GPIO0 (`-D LED_STRIP_BUTTON_PIN=0`, Button2, read only,
    after boot): tap = strip on/off; held 1 s and released = next preset (or the
    next colour when no preset is saved); held 10 s to 30 s and released =
    factory reset through the same request as the panel's button. The reset is
    taken on release only and a press longer than 30 s does nothing, so a line
    held low for good (a serial terminal asserting DTR alone through the
    auto-download circuit) can never wipe the board. The key is only watched
    once it has read released after boot.
  - `LED_STRIP_README.md`: how to flash over USB-C, back up the original WLED
    flash first (`esptool.py read_flash 0 0x400000`) and erase on the first
    flash.
  - Not included yet: PWM outputs (GPIO25/26/27), the microphone (GPIO36).
- LED strip: the same one-wire strip types as WLED, on NeoPixelBus (the library
  WLED uses) instead of Adafruit NeoPixel. Pinned: `makuna/NeoPixelBus@2.8.4` on
  the Arduino 2.x envs (ESP32, ESP32-C3: RMT channel 0); the C6 uses the
  library's CORE3 branch at `76afe83`, whose RMT method runs on IDF 5's new
  driver (2.8.4 has only bit-bang on the C6, and its RMT method uses the legacy
  driver that IDF 5 refuses next to the new one).
  - Types (`stripType`, stored as `ty`; indices are append-only): 0 WS2812B /
    WS2813 / WS2815 (800 kHz), 1 WS2811 400 kHz, 2 SK6812 RGB, 3 GS8208,
    4 TM1914, 5 SK6812 RGBW, 6 WS2814 RGBW/RGBWW, 7 TM1814 RGBW, 8 UCS8904 RGBW
    (16 bits per channel).
  - Colour order GRB, RGB, BRG, RBG, GBR, BGR (`colorOrder`, same indices as
    since 9.225; a name such as `"BRG"` is also accepted). It is now applied in
    software, so changing it no longer rebuilds the output.
  - RGBW strips: a white channel derived from the colour with WLED's modes
    (`whiteMode`: none, brighter, accurate, dual, max; stored as `wm`) and a
    manual white value (`white` 0-255, stored as `wh`; also read from
    `color.w`). As in WLED, the manual value only acts in "none" and "dual".
  - `led/state` (and the cloud status) gains `white` and `color.w`, and
    `color_mode` becomes `rgbw`, for RGBW strips only; RGB strips publish
    exactly what they did. Home Assistant discovery announces RGBW strips with
    the `rgbw` colour mode, and is sent again when a strip changes between RGB
    and RGBW.
  - A `/led.json` saved by an older firmware has no `ty`, `wm` or `wh` and loads
    as WS2812B with its saved order and no white: exactly what it drove before.
    Unknown values (from a newer firmware) fall back to the same defaults.
  - Panel: "Tipo de fita" and, for RGBW, "Canal branco" in the strip's settings,
    and a "Branco" slider next to the brightness (shown only where it acts).
    The strip test now also lights the white channel on RGBW strips. The labels
    of these lists, the colour orders and the palettes now come from
    `/ledstate` (`types`, `whiteModes`, `orders`, `palettes`) instead of the
    panel's script, which every board embeds: the ESP8266 image, which has no
    strip, is 48 bytes smaller rather than larger.
  - `tools/test_led_types.py` (+ `test_led_types.cpp`): parsing, old-config
    defaults, wire order, white calculation, and the panel/firmware lists.
- LED strip, parts 3 and 4 of "the same strip types as WLED": clocked strips
  and analog (PWM) strips. New type indices, appended (0-8 unchanged):
  9 APA102 / SK9822, 10 WS2801, 11 LPD8806, 12 LPD6803, 13 P9813,
  14 PWM 1 channel, 15 PWM CCT (warm + cool white), 16 PWM RGB, 17 PWM RGBW,
  18 PWM RGBWW (R, G, B, warm, cool).
  - Clocked strips go out on the SPI peripheral (NeoPixelBus `*SpiHzMethod`),
    on any data and clock pins, at WLED's five clock steps (1, 2, 5, 10,
    20 MHz; 1 MHz by default). The colour order is still applied in software;
    switching to a clocked type from the panel sets the chip's usual order.
  - PWM strips drive one LEDC output per channel (Arduino 2.x and 3.x APIs),
    with WLED's five frequency steps around `WLED_PWM_FREQ` (19 531 Hz on the
    ESP32, 9 765 Hz on C3/C6) and up to 12 bits. Gamma is applied at full
    resolution. As in WLED, the whole strip is one pixel: effects run on that
    pixel. The LED count stays saved for a later digital strip.
  - Colour temperature for CCT and RGBWW: kept and published in Kelvin
    (2700-6500 K). Commands take `cct` as WLED does (0-255 or Kelvin) and
    `color_temp` as Home Assistant does (Kelvin, or mireds below 1000); RGBWW
    also takes Home Assistant's `color.c`/`color.w`.
  - Pins: `pins` (data first, then the clock or PWM channels 2-5) and
    `busSpeed` (0-4) go with `stripType` and are applied together only when
    valid: every pin an allowed output, none held by another feature, none
    repeated (the clock differs from the data pin). Otherwise nothing changes
    and `/ledstate` reports `hwError` (2 invalid, 5 taken, 8 missing, 9
    repeated).
  - `/led.json` gains `p2` (extra pins), `fq` (speed step) and `ct` (Kelvin),
    all read as `doc[key] | default`; a file without them loads exactly as
    before. A clocked or PWM type saved without its pins falls back to
    WS2812B.
  - MQTT / Home Assistant: `color_mode` and the discovery's colour mode follow
    the type: `brightness` (1 channel), `color_temp` (CCT, with
    `color_temp_kelvin`), `rgb`, `rgbw`, `rgbww`; discovery is sent again when
    the mode changes. New state fields (`color_temp`, `color.c`) are optional
    and only on the types that have them; one-wire RGB/RGBW strips publish
    what they did.
  - SP803E: `-D LED_STRIP_PWM_PINS=25,26,27`, offered as the default PWM pins.
  - Panel: the strip's type selector shows the clock pin, or one pin per PWM
    channel, plus the speed, applied with one button; a colour-temperature
    slider for CCT/RGBWW. The built-in palette gradients are now served by the
    firmware once (`/ledstate?pal=1`, from the same stops the strip uses)
    instead of living in the panel's script, so the ESP8266 image, which has
    no strip, does not grow.
  - Tests: type parsing, pin validation, old-config defaults for the new
    fields, PWM channel mapping, speeds and CCT conversions.
- Irrigation C6 (`ESP32C6_IRRIGATION`, and its debug env): no longer built with
  `LED_STRIP` (nor NeoPixelBus). No irrigation board has a strip, and with the
  new strip types the image would have kept only ~9 KB of OTA headroom; without
  the strip it has ~128 KB.

### Changed

- Build tools: `terser` 5.51.4 (GHSA-6jpm-p5cq-9q44), used only to minify the
  web panel at build time.

### Para testers

- Nova placa suportada: BTF-Lighting SP803E (o controlador de fitas que vem com WLED), com atualização própria pela cloud.
- Na SP803E, o botão da placa: toque curto liga e desliga a fita; carregar 1 s e largar passa à cor ou ao preset seguinte; carregar entre 10 e 30 s e largar repõe as definições de fábrica.
- A fita LED passa a usar a biblioteca do WLED e aceita fitas RGB de um fio (WS2812B, WS2813, WS2815, WS2811 a 400 kHz, SK6812, GS8208 e TM1914), com escolha da ordem das cores.
- Fitas RGBW: SK6812 RGBW, WS2814, TM1814 e UCS8904, com um controlo de branco no painel da placa e a escolha de como o branco é calculado a partir da cor.
- Fitas com relógio: APA102, SK9822, WS2801, LPD8806, LPD6803 e P9813; escolhes o pino de dados, o pino do relógio e a velocidade.
- Fitas analógicas por PWM, de 1 a 5 canais (uma cor, branco quente e frio, RGB, RGBW e RGB com branco quente e frio); um pino por canal e, na SP803E, os GPIO25, 26 e 27 já vêm escolhidos.
- Numa fita PWM a fita toda é um só ponto de luz, por isso os efeitos mudam a cor da fita inteira.
- As fitas de branco quente e frio têm controlo de temperatura de cor, em Kelvin, também no Home Assistant.
- O painel só muda o tipo e os pinos quando carregas em «Aplicar» e avisa se um pino for inválido, estiver ocupado ou repetido.
- Uma fita que já estava configurada continua igual depois de atualizar, sem precisar de mexer em nada.
- A Rega deixa de levar o código da fita LED, que nenhuma Rega usa, e ganha espaço para as próximas atualizações.
- Ainda falta: as apps OnOfre e a cloud não mostram o branco nem a temperatura de cor das fitas; por agora usem o painel da placa ou o Home Assistant.

## [9.249] - 2026-12-06

### Fixed

- ESP8266: an update image the board cannot boot is refused before it is
  activated. The core's Updater only checked the first byte (0xE9) and the
  flash size in the header; ESP32, ESP32-C3 and ESP32-C6 images share that
  byte and their size field (0x30 = 8 MB on an ESP32) reads as 2 MB on an
  ESP8266, so they were written, eboot copied them over the firmware and the
  board never booted again -- recoverable only over USB. The panel's own
  check was the same first byte. `include/OtaImage.h` now also requires
  eboot's entry point in the ESP8266's IRAM and an ESP8266 application at
  0x1000; it runs inside `Update.end()` as a signature verifier that expects
  no signature, so it covers the cloud update, «Procurar atualização» and the
  manual `.bin` upload. Every published ESP8266 image from 6.666 to 9.248
  passes; the 9.248 ESP32, C3 and C6 images are refused.
- ESP8266: «Atualizar para a 9.248» on a configured board (pzem-geral, with
  a PZEM and a local MQTT broker) failed with «Memória insuficiente para
  ligação TLS» and could never succeed. Before the TLS gate the update now
  also frees the PZEM's serial port (kept for the whole boot since 9.246, in
  the middle of the heap) and the mDNS responder. If the gate still fails,
  the device leaves a mark in RTC memory and restarts, as it already did
  after a failed update; the next boot clears the mark (one retry, never a
  loop) and goes straight to the update once Wi-Fi is up, before the panel,
  local MQTT, the cloud sync and the sensor drivers take the heap back.
  Buttons and relays keep working meanwhile; without Wi-Fi in 90 s the boot
  carries on as usual. No static RAM added (49,792 bytes, as 9.248).
- ESP8266 setup network (captive portal): when the largest free block cannot
  hold the page's 4 KB buffer, the request gets 503 instead of aborting the
  board (`abort oom 4096B` in `AsyncResponseStream`, seen on 9.248 boards
  that then came back in setup mode again and again).
- Web panel: when the device refuses a manually uploaded image, the panel
  shows the device's reason instead of a generic failure.

### Para testers

- ESP8266: a atualização já não falha com «Memória insuficiente para ligação
  TLS»: liberta memória e, se preciso, reinicia e atualiza logo no arranque.
- ESP8266: recusa imagens de outros chips (ESP32/C3/C6), que deixavam a placa
  sem arrancar.
- O painel mostra o motivo quando um envio por ficheiro é recusado.
- A página de configuração responde com erro em vez de reiniciar quando falta
  memória.
- Escolham sempre a imagem da vossa própria placa; uma placa que deixou de
  arrancar recupera-se por USB, sem perder a configuração.

## [9.248] - 2026-12-05

### Fixed

- ESP8266 web panel with a dozen features (reported with virtual switches):
  `/config` never finished loading, saving stayed on «A guardar…», and a
  backup restore was refused as «outra variante de hardware». Measured on a
  bench ESP8266 with the cloud connected, from 0 to 10 virtual switches:
  - Each actuator carried four 128-byte topic buffers and each sensor two.
    They are now built when needed (`include/FeatureTopic.h`). Free heap with
    six virtual switches went from 6.8 KB to 11.9 KB and the largest free
    block from 3.7 KB to 11.3 KB.
  - `GET /config` and `/backup` copied the reply twice inside the web server;
    a failed copy went out as 200 with an empty body. Both now stream from the
    one serialized copy, compact instead of pretty (about a third smaller).
  - `POST /config` with ten features aborted out of memory (`abort oom` in
    the pin plan) and then failed to persist. The raw request body is freed
    once parsed, the ESP8266 answers `{result}` instead of echoing the whole
    configuration, the panel no longer sends the read-only diagnostic fields,
    and `persist()` writes the file one feature at a time through
    `AtomicJsonWriter` (same bytes, same atomic rename) instead of building
    the whole configuration in a second document.
  - The panel gives up on a request after 20 s with a message instead of
    waiting forever, and the restore checks the variant only when it knows
    the device's (the firmware checks it again).

### Para testers

- Placas ESP8266 com muitas funções (por exemplo interruptores virtuais): o
  painel volta a abrir e a guardar. Testado numa placa com 10 interruptores.

## [9.247] - 2026-12-04

### Added

- New env and OTA variant `ESP32C6_DEYE_8M` / `ESP32-C6-DEYE-8M`: the Deye
  bridge on an 8 MB ESP32-C6 with Wi-Fi provisioning over Bluetooth
  (WiFiProv, Security 1) instead of the access point, so the OnOfre apps find
  and set up the board by themselves. Own partition table
  (`partitions_custom_c6_deye_8m.csv`, two 3.2 MB app slots and a core dump).

### Fixed

- BLE provisioning with NimBLE-Arduino as the Bluetooth host:
  - The precompiled `libprotocomm.a` is built against the IDF NimBLE headers,
    where `ble_gatt_chr_flags` is `uint32_t`; NimBLE-Arduino has `uint16_t`,
    so it walked the characteristic array 28 bytes at a time instead of 32,
    registered only `prov-ctrl` and the apps waited forever for the other
    endpoints. IDF v5.5.5 `protocomm_nimble.c` is now built in the project
    against the NimBLE-Arduino headers (`src/protocomm_nimble_arduino.c`).
  - NimBLE-Arduino's `nimble_port_init()` does not start the radio
    controller; `beginBleProvison()` starts it before WiFiProv.
  - The security manager stays in this build: with it compiled out, a phone
    holding a bond for the board's address started link encryption and
    nothing answered the controller's LTK request, so the link stalled.
  - Provisioning advertises under a static random address derived from the
    Bluetooth MAC, so stale bonds and GATT caches for the public address are
    not reused.
- `beginBleProvison()` passed an uninitialised `service_key` pointer.

### Para testers

- Nova ponte Deye para placas ESP32-C6 de 8 MB: a app OnOfre encontra a placa
  por Bluetooth e configura o Wi-Fi sozinha, sem ter de passar pela rede
  «OnOfre-…» da placa. As pontes Deye de 4 MB continuam como estavam.

## [9.246] - 2026-12-04

### Fixed

- PZEM on ESP8266 (`PZEM_004T_V01` and `PZEM_004T_V03`): the board aborted
  every thirty seconds once a local MQTT broker was connected. Each reading,
  every five seconds, built the meter's SoftwareSerial port and freed it again,
  ~2.5 KB of buffers each time; the heap fragmented until a read found no 2564
  contiguous bytes and `new[]` aborted. The 9.245 crash report named it:
  `falha abort oom 2564B` in `EspSoftwareSerial::UARTBase::beginRx` from
  `PZEM004T::PZEM004T` in `Sensor::loop()`. The port is now built once per
  boot and kept (`pzemV01On` / `pzemV03On` in `src/Sensors.cpp`), and only
  when the largest free block can hold it: otherwise the read is skipped and
  logged (`pzem: sem memoria`), where a failed allocation was an abort. Test:
  `tools/test_pzem_serial_kept.py`.

### Para testers

- Os PZEM em placas ESP8266 deixam de reiniciar a cada 30 segundos quando
  também estão ligados a um broker MQTT local (Home Assistant).

## [9.245] - 2026-12-04

### Fixed

- Restart report: release firmware never sent it. The boot step that reads it
  from RTC memory (`restartreport::takeAtBoot()`), and the log's own
  `arranque fw … motivo …` line, sat in the debug-only boot banner, so
  9.243 and 9.244 wrote a report before every requested restart and (ESP8266)
  crash, and the next boot never took it. They now run in every build
  (`recordBoot()` in `src/main.cpp`), and the wiring test checks that the call
  is outside any `#ifdef DEBUG_ONOFRE` instead of only that it exists. A report
  already sitting in a board's RTC memory from 9.243/9.244 is sent by the
  first 9.245 boot after a software restart.

### Para testers

- O motivo do último reinício passa mesmo a aparecer no painel do CloudIO. Na
  9.243 e na 9.244 a placa guardava-o mas não o enviava.

## [9.244] - 2026-12-04

### Added

- Restart report on a crash (ESP8266). The core's crash handler now writes
  the report too (`custom_crash_callback`), so a board that crashes in a loop
  explains itself to the cloud on the next boot instead of only with a USB
  cable. Its first line says what crashed and where, e.g.
  `falha exc 28 pc 4020a1b2 addr 00000000 oom 1024B @4020c3d4 bt 20a1b2 ...`:
  the kind (`exc <cause>`, `abort` for abort/panic/assert, `wdt-sw`, `pilha`
  for stack smashing), the program counter and faulting address of an
  exception, the last allocation that came back empty, and up to twelve code
  addresses from the stack with their leading `40` dropped, to decode against
  the release's `.elf`. The log tail follows, as for a requested restart.
  Nothing on that path allocates: the image is on the stack and the log is
  read in place (`deviceLogTailInto`). The cloud already stores and shows it
  (cloudio#86). A hardware watchdog still leaves only the chip's reset reason,
  and so does a crash on the ESP32.

### Para testers

- Se uma placa ESP8266 (PZEM, HAN, interruptores) reiniciar sozinha por uma
  falha, o painel do CloudIO passa a mostrar onde foi, sem ser preciso ligar
  um cabo.

## [9.243] - 2026-12-04

### Added

- A presence sensor (`PIR`, `LD2410`, `LD2420`) can switch outputs of its own
  device, with no broker or cloud in between. Two new optional sensor fields:
  `motionOutputs`, the ids of up to four lights or switches of the same device
  to switch on when presence is detected, and `motionOffDelay`, the seconds
  without presence after which they are switched off again (0, the default,
  leaves them on). Only what the sensor switched on itself is switched off: an
  output that was already on is left as it was. A detection during the delay
  cancels it, and an output switched off by hand while the room is occupied
  stays off. Covers, gates and valves are never driven. A PIR is now read on
  every loop pass for this, instead of once per `delayRead`; what it publishes
  is unchanged. Both fields travel with the stored configuration and with a
  backup, are shown only to the web panel (the cloud sync does not carry
  them), and an update that omits them leaves them as they are. The decision
  lives in `include/MotionOutputs.h` with a host test
  (`tools/test_motion_outputs.cpp`).
- Web panel: «Ao detetar presença, ligar» and «Desligar ao fim de» on the
  presence sensors, in Funções.
- Hi-Link HLK-LD2412 presence radar as a new sensor driver, `LD2412` (100,
  family SECURITY), on ESP32 boards. It is read at 115200 8N1 on the same two
  pins as the other radars (RX, TX); the radar reports by itself, so nothing is
  ever written to it. `include/Ld2412.h` reads its frames by the length each
  one declares, which covers the normal report with or without the trailing
  detection distance and the longer engineering report, and resynchronises on
  noise or a cut frame (host test: `tools/test_ld2412.cpp`). The state
  published has the LD2410's own keys (`occupancy`, `motion`,
  `movingTargetDistance`/`Energy`, `stationaryTargetDistance`/`Energy`,
  distances in cm), so Home Assistant discovery, the cloud and the apps treat
  it as they treat an LD2410. It takes the presence automation above. **The
  cloud must know the driver before a device with one syncs** (CloudIO
  `FeatureDriver.LD2412`).

- Restart report. Before a restart the device asked for itself, it writes the
  reason and the last lines of its log to RTC memory (which survives a
  software restart and is cleared by a power cut); the next boot reads it once
  and sends it to the cloud with the configuration sync, as `lastRestart`,
  together with the chip's own `resetReason` for every boot. The log lived in
  RAM and died with the restart it should have explained, so a device stuck
  restarting could only be diagnosed with a USB cable. Every restart request
  now names its reason (`requestRestart("...")`). On the ESP8266 the report
  sits after the bootloader's OTA area in RTC memory (block 32) and costs no
  static RAM. Host test: `tools/test_restart_report.cpp`. **The cloud stores
  and shows it from cloudio#86**; older clouds ignore the two fields.

### Fixed

- Cloud MQTT recovery: the count of controlled restarts was cleared as soon as
  the link came up, so a failure that struck after connecting restarted the
  device every thirty seconds without ever reaching the cap of three (a PZEM,
  3 Dec 2026). It is now cleared only once the link has held for two minutes.
- Web panel: a configuration answer that is not valid JSON is never taken as
  the configuration, and `/config` answers 507 with the free memory when it
  cannot build the document. The panel used to go blank. The cause on the
  Deye bridge: ArduinoJson 7 links a `const char[N]` by pointer, so settings
  copied into a temporary were serialised after they were gone.
- Deye: a failed poll no longer reaches the local MQTT broker as an empty
  reading, which blanked Home Assistant's solar card; the discovery now gives
  the sensors an expiry, so a bridge that stops answering shows unavailable.
- Web panel: a checkbox inside a form field was drawn as a full-width input
  with its label underneath.

### Para testers

- **Sensor de presença liga luzes sozinho**: nos sensores PIR, LD2410 e
  LD2420 há uma opção nova em Funções, «Ao detetar presença, ligar». Escolhes
  até quatro luzes ou interruptores da mesma placa e, se quiseres, ao fim de
  quantos segundos sem presença se desligam (0 = não desligar). Funciona na
  própria placa, sem Wi-Fi, MQTT nem cloud. Só desliga o que foi o sensor a
  ligar: uma luz que já estava acesa fica como estava.
- **Radar de presença LD2412**: novo tipo de sensor, «Presença (LD2412)», em
  Funções → Nova função, nas placas ESP32. Liga-se como os outros radares
  (RX e TX) e dá presença, movimento e as distâncias do alvo parado e do alvo
  em movimento.
- **A placa conta porque reiniciou**: antes de reiniciar guarda o motivo e as
  últimas linhas do registo, e no arranque seguinte manda-os para a cloud. No
  painel do CloudIO, no detalhe do dispositivo, aparece «Último arranque» e
  «Último reinício pedido pela placa». Se um equipamento reiniciar sozinho,
  já não é preciso ligar um cabo para perceber porquê.
- **Um equipamento que perdia a ligação à cloud logo depois de ligar deixa de
  reiniciar sem parar**: ao fim de 3 tentativas continua a funcionar só na rede
  local até ser desligado da corrente.
- **O painel local do dispositivo deixa de ficar em branco** quando a placa
  está com pouca memória.

## [9.242] - 2026-12-03

### Added

- Deye hybrid inverter read over Bluetooth LE through its WiBLE logger stick,
  as a new sensor driver `DEYE_BLE` (99, family ENERGY). The WiBLE stick has
  no Modbus TCP port, so `DEYE_SOLARMAN` cannot reach it; this driver writes
  `AT+INVDATA=8,<Modbus RTU frame>` to the stick's GATT service (0x0922, write
  0xFEC7, notify 0xFED8) and reassembles the `+ok=<hex>` reply from however
  many notifications it arrives in. It reads the same register blocks and
  decodes them with the same map as `DEYE_SOLARMAN`, splitting any block to
  at most 14 registers per request, and publishes the very same reading
  (`"inverter":"DEYE"`), so the cloud and the apps need no change.
- The stick serves one Bluetooth client at a time and the Deye app and cloud
  stall while one stays connected. By default each poll connects, reads and
  disconnects (`deyeBleKeep: false`); keeping the link up is a setting. The
  logger is found by its Bluetooth address, or by scanning (an advertised
  name containing `deyeBleName`, else the Deye service or a name starting
  with "DEYE") when no address is set; the address that answered is published
  as `logger`. New feature fields: `deyeBleAddress`, `deyeBleName`,
  `deyeBleKeep`; `deyeModel`, `deyeSlaveId` and `delayRead` as over IP.
- Built with NimBLE-Arduino 2.5.2 (central role only) and only where it fits:
  ESP32_RELEASE, ESP32_TEST and ESP32_DEBUG (8 MB). The stack costs about
  232 KB on the classic ESP32 and 373 KB on the C6, so the 4 MB builds
  (ESP32_4M_*, every C6 and C3 build) do not carry it. A
  USB-only bench env, `ESP32C6_DEYE_BLE_BENCH`, runs it on a 4 MB C6 with a
  single-slot partition table (no OTA). The Bluetooth stack starts only when
  an inverter feature polls, and only with 50 KB of heap free.
- Both Deye drivers also read the inverter's run state (holding register 500
  on the three-phase map, 59 on the single-phase) and its alarm and fault
  words (553..558 / 101..106), after the power figures and as a best effort,
  and publish them additively: `runState` (0 standby, 1 self-check, 2 normal,
  3 alarm, 4 fault), `alarmWords`, `faultWords` and `faults` (the active Fxx
  codes). Addresses from ha-solarman; not yet checked on hardware. Home
  Assistant gets a «Run State» entity; the panel says when the inverter
  reports itself stopped, since its zero load and zero grid are then not
  measurements.
- Host test for the Bluetooth protocol (`tools/test_deye_ble.cpp`, built and
  run by `tools/test_deye_ble.py`), with the nine block frames of the ESPHome
  bridge this replaces as expected commands.
- Both Deye drivers now read everything the ESPHome Deye bridge gave Home
  Assistant: the three-phase map reads the bridge's nine blocks (93
  registers), the single-phase map six blocks of ha-solarman's
  `deye_hybrid` (unverified on hardware). The extra figures go into the same
  message as one `detail` object (energy counters for today and in total,
  temperatures, per-phase grid, CT, inverter output and load voltages and
  powers, UPS, PV1..PV4 power, voltage and current); every existing key stays
  as it was. Home Assistant gets one entity per figure, named as the bridge
  named them, so a feature called "Deye SUN-10K" gets the bridge's entity ids
  (`sensor.deye_sun_10k_<key>`). The entities that already existed keep their
  unique ids; their names now follow the bridge's («Load Power», «Battery
  SOC», «Total Energy Bought»…). Removing the feature now also removes all its
  entities.
- `serial`: the inverter's serial number (holding registers 3..7), read once
  per boot, so the cloud can tie the board to the inverter it already knows.
- `gridStop`: true while the inverter is off grid on overvoltage — a grid
  phase at or above 253 V with grid and load both at 0; run state stays
  "normal" through these stops. `gridRelay`: the inverter's own grid relay
  (three-phase: bit 2 of register 552; single-phase: register 194), read with
  the alarm words at no extra request on the three-phase map. Both are Home
  Assistant binary sensors. `pollMs`: how long the poll took.
- On ESP32 the local MQTT packet buffer grows past its 1000 bytes when a
  message needs it (a full inverter reading is about 1.1 kB) instead of the
  message being dropped.
- `ESP32C6_DEYE`: firmware for a 4 MB ESP32-C6 whose only job is to be the
  Deye Bluetooth bridge, with over-the-air updates. Its partition table
  (`partitions_custom_c6_deye.csv`) keeps two OTA slots, grown to 0x1F0000
  (1.94 MB) each by dropping the core-dump partition and leaving 64 KB for the
  stored configuration. To fit them with 64 KB to spare it leaves out what a
  bridge has no use for, each behind a new build flag that changes nothing
  elsewhere: the TMF882X and LD2410 drivers (`NO_TMF882X`, `NO_LD2410`), the
  PZEM's OLED display (`NO_OLED_DISPLAY`), the irrigation scheduler
  (`NO_IRRIGATION`: the device reports an empty schedule and refuses edits),
  KNX (`NO_KNX`) and the HAN meter reader (`NO_HAN`); NimBLE is built without
  pairing or stored bonds, which the WiBLE stick does not use. A driver left
  out is refused like an unknown one. It updates from its own OTA variant,
  `ESP32-C6-DEYE`, added to the release matrix. Moving a board to it from any
  other table needs a USB erase (Wi-Fi and features are lost).

- Garage gates: `sensorInverted`, per gate, for a limit sensor that reads
  the other way round (a normally closed contact, or one fitted at the open
  end), which made the apps, Alexa/Google and Home Assistant show the gate
  open when closed. Off by default and only stored when set, so every
  existing gate reads as before; applied at boot and on every sensor change.
  A config update without the field leaves it alone; one that flips it
  re-reads the sensor and reports the state at once. It is in the gates'
  feature payload and on the device panel (Funções → the gate →
  «Inverter o sensor do portão»). The cloud can set it too, and nothing else
  of the config: `SENSOR_INVERTED:<uniqueId>:<0|1>` on `config/set`, applied
  only to a `GARAGE_PUSH` feature. Older firmware ignores the command.
- Setup access point: a JSON API for the OnOfre apps to set up Wi-Fi on a new
  board without the HTML form, on every board that sets up Wi-Fi through the
  access point (not ESP32C3_HAN, which uses Bluetooth). `GET /api/info`
  (chip, version, model, templates), `GET /api/scan` (networks, strongest
  first), `POST /api/wifi` (tries the network with the access point still up
  and stores nothing unless it joins) and `GET /api/wifi/status`
  (`connecting`, `connected`, `wrong_password`, `no_ap`, `failed`). Reachable
  only from the access point, like the portal. Passwords never reach a log.
- mDNS on the ESP8266: the board type is published as `mcu`, as on the ESP32,
  instead of as a second `wifi` record.

### Changed

- Setup portal form: the Wi-Fi password field takes 63 characters (it took
  24).

### Para testers

- **Inversor Deye por Bluetooth**: para quem tem um inversor Deye com o
  logger Bluetooth (WiBLE), que não aparece na rede local e por isso não
  funciona com «Inversor Deye (por IP)». Nas placas ESP32 de 8 MB há uma
  função nova, «Inversor Deye (por Bluetooth)», em Funções → Nova função.
  Não usa pinos: basta escolher o modelo (trifásico ou monofásico); o
  endereço Bluetooth do logger é opcional — sem ele, a placa procura o
  logger sozinha, e o nome (normalmente o número de série impresso no
  logger) ajuda quando há mais do que um. A placa tem de estar ao alcance do
  logger, a poucos metros.
- O logger só aceita uma ligação Bluetooth de cada vez. Por isso, em «Ler e
  desligar» (o modo por omissão), a placa liga-se, lê o inversor e larga o
  logger logo a seguir, e a app e a cloud da Deye continuam a funcionar. Em
  «Manter ligado» as leituras ficam mais rápidas, mas a app da Deye deixa de
  atualizar enquanto a placa estiver ligada. Se aparecer «logger não
  encontrado», fechem a app da Deye no telemóvel (ela também ocupa a ligação)
  e confirmem que nenhum outro leitor (por exemplo um ESP32 com ESPHome) está
  ligado ao logger.
- Nos dois inversores Deye (por IP e por Bluetooth) o cartão de energia
  passa a mostrar o estado do inversor e os códigos de avaria (Fxx). Quando o
  inversor diz que está parado, o cartão avisa que o consumo e a rede a zero
  não são medições. Digam-nos se o estado e os códigos batem certo com o
  ecrã do inversor ou com a app da Deye.
- **Home Assistant com o inversor Deye**: a placa passa a enviar tudo o que
  a ponte ESPHome enviava (contadores do dia e totais, temperaturas, tensões
  e potências por fase, PV1 a PV4, …), com os mesmos nomes. Para ficar com os
  mesmos IDs de entidade da ponte ESPHome, deem à função o mesmo nome do
  dispositivo ESPHome (por exemplo «Deye SUN-10K») e apaguem antes as
  entidades antigas. Há também «Grid Stop», que acende quando o inversor sai
  da rede por sobretensão (uma fase a 253 V ou mais), e «Grid Relay», o relé
  de rede do próprio inversor. Digam-nos se o «Grid Stop» acende nas mesmas
  alturas em que o inversor mostra a paragem.
- **Ponte Deye numa ESP32-C6 de 4 MB**: há agora um firmware próprio para
  uma C6 de 4 MB que só serve de ponte Bluetooth para o inversor Deye, com
  atualizações pela cloud. Não tem rega, KNX, contador HAN nem ecrã OLED.
  Para passar uma placa para este firmware é preciso apagá-la por USB, e
  perde-se o Wi-Fi e as funções configuradas.
- **Portão de garagem ao contrário**: se a app mostra o portão aberto
  quando está fechado (e ao contrário), o sensor de fim de curso lê ao
  contrário do que a placa esperava. No painel do dispositivo, em Funções →
  o portão, liguem «Inverter o sensor do portão» e gravem: o estado fica
  logo certo na app, na Alexa/Google e no Home Assistant. A opção chega
  também às apps numa próxima versão delas.
- No portal de configuração (a rede «OnOfre-…»), a palavra-passe do Wi-Fi
  pode agora ter até 63 caracteres; até aqui ficava cortada nos 24.

## [9.241] - 2026-12-03

### Fixed

- HAN: two keys of the reading were published with a stray parenthesis
  (`reactiveEnergyRI)` and `activeEnergyExport)`), while Home Assistant's
  discovery reads `reactiveEnergyRI` and `activeEnergyExport`, so those two
  entities never received a value. A host test now checks that every key
  Home Assistant reads for the HAN is one the driver publishes.

### Documentation

- README: only the panel's own login can be changed in the panel (Sistema →
  Acesso e cópia); the access point's password cannot.
- LED_STRIP_README: 31 effects, all sent to Home Assistant (it said 24 and
  listed 10).

### Para testers

- **Contador HAN no Home Assistant**: as entidades da energia reativa e da
  energia ativa exportada passam a ter valor; até aqui ficavam sempre vazias.

## [9.240] - 2026-12-03

### Added

- Deye hybrid inverter read over the LAN through its Solarman Wi-Fi logger
  (TCP 8899, Solarman V5 framing around Modbus RTU), as a new sensor driver
  `DEYE_SOLARMAN` (98, family ENERGY). ESP32, C3 and C6 only: the ESP8266
  build does not carry it. No pins: each feature stores the logger host,
  the logger serial, the model (`3P` three-phase LV, verified on a
  SUN-10K-SG05LP3; `1P` single-phase, from the ha-solarman map and not yet
  verified on hardware), the Modbus slave id and the poll interval (30 s by
  default, 10 s minimum). The socket work runs on its own task, so a slow or
  absent logger never holds the feature lease that buttons and the web
  handlers wait on.
- Each poll publishes one JSON message with load, PV, grid and battery power,
  SOC, battery voltage and current, grid voltage and frequency and the
  lifetime import, export and production in kWh, tagged `"inverter":"DEYE"`;
  a failed poll publishes only the reason. Home Assistant gets one entity per
  value. The panel offers «Inversor Deye (por IP)» on ESP32 boards, edits its
  settings and shows consumption, solar, grid and battery in the energy card.
- Host test for the protocol (`tools/test_solarman_v5.cpp`, built and run by
  `tools/test_solarman_v5.py`).

### Documentation

- Expand the firmware-signing TODO into a phased proposal covering design review,
  separate ESP8266/ESP32 validation, key custody, fleet migration, and physical
  serial recovery. Planning only: no signature enforcement or signing keys added.

### Para testers

- **Inversor Deye pela rede**: nos ESP32 (incluindo C3 e C6) há uma função
  nova, «Inversor Deye (por IP)», em Funções → Nova função. Não usa pinos:
  pede o IP (ou nome) do logger Solarman ligado ao inversor, o número de
  série impresso no logger e o modelo (trifásico ou monofásico). A placa lê
  o inversor a cada 30 segundos e mostra consumo, produção solar, rede e
  bateria no cartão de energia, também no Home Assistant. O modelo
  trifásico foi validado num SUN-10K-SG05LP3; o monofásico ainda não foi
  testado num inversor real — digam-nos se os valores (sobretudo os sinais
  da rede e da bateria) batem certo com a app da Deye.

## [9.239] - 2026-12-01

### Added

- Boiler (central heating) and Room Thermostat templates, linked over
  ESP-NOW: the thermostat (SHT4x) sends the room temperature and setpoint,
  the boiler drives the pump and the heater from its water and return
  probes, with a 20x4 LCD and buttons. Only on the general ESP32 builds
  (`-D BOILER_SUPPORT`); the water meters and the irrigation controller
  have no room for it.
- LTR303 readings in lux.

### Fixed

- The TOFSense template was refused when chosen (the template upper bound
  stopped at the water meter).
- PZEM-004T v1.0: energy is now reported in kWh. The module counts Wh,
  so a meter at 6682 kWh showed as 6682526 kWh in the panel, Home
  Assistant and the cloud.

### Security

- The boiler only listens to the thermostat it paired with (the first one
  heard); anything else in range is ignored. "Esquecer termostato" in the
  panel pairs again.
- A room temperature nobody has refreshed in 10 minutes is forgotten and
  stops driving the pump, and it is no longer written to flash.

### Para testers

- **Caldeira e termóstato (aquecimento central)**: há dois templates novos
  nos ESP32 (não nos C3/C6): «Caldeira» e «Termostato». O termóstato manda
  a temperatura da sala à caldeira por ESP-NOW, sem router no meio. A
  caldeira fica emparelhada com o primeiro termóstato que ouvir; para trocar,
  usem «Esquecer termostato» no painel da caldeira.
- **PZEM-004T v1.0**: a energia passa a aparecer em kWh (estava a aparecer
  em Wh com a unidade errada). O equipamento com o PZEM v1 também já liga
  à cloud (era a cloud que o recusava, corrigido do lado do servidor).

## [9.238] - 2026-11-30

### Added

- LED strip: the state sent to the cloud now carries the second and third
  colours (`c2`, `c3` as `[r,g,b]`), the active preset slot (`ps`, 0 = none)
  and the name of each of the eight slots (`presets`, "" for a free one), so
  the apps can show and pick palettes and presets. When the message would not
  fit the MQTT packet, the slot names are dropped first, then the segments.

### Para testers

- **Fita LED nas apps**: com a próxima versão das apps, a fita passa a ter lá
  as paletas, a 2.ª e 3.ª cor e as 8 predefinições (tocar aplica, tocar e
  manter guarda). Atualizem a fita para esta versão.

## [9.237] - 2026-11-30

### Added

- LED strip: WLED-style colour palettes (42 built-in, four custom ones whose
  colour stops are kept on the device, and duo/tri/gradient palettes built from
  the strip's own colours). Palettes drive every effect that paints more than
  one colour.
- LED strip: second and third colours, used by the palettes and by effects
  that have a background or a highlight.
- LED strip: seven new effects (Sinelon, Bouncing Balls, Fireworks, Pacifica,
  Colorwaves, TwinkleFox, TwinkleCat), added at the end of the list so the
  index of every existing effect stays the same.
- LED strip: eight preset slots kept in `/led_presets.json`, with an optional
  preset applied at boot; dynamic patterns; a nightlight that fades out over a
  number of minutes; and per-segment reverse, mirror, grouping, spacing and
  offset.

### Changed

- LED strip controls, in the main panel and on `/led`, keep what was just
  clicked on screen instead of being overwritten by the queued answer of
  `/led/set`, and confirm the real state from `/ledstate` about 250 ms later.
- The saved strip state only gains fields: a strip saved by an older version
  loads with the new settings at their defaults.

### Fixed

- A colour fade on the strip stopped one step short of the requested colour
  (red to blue ended at 12/0/242), because the last step was not redrawn.

### Para testers

- **Fita LED com paletas e predefinições**: na página da fita há agora
  paletas de cores ao estilo WLED (incluindo 4 personalizadas), uma 2.ª e
  3.ª cor, 7 efeitos novos, 8 predefinições que podem ser gravadas e uma
  delas aplicada ao arrancar, padrões dinâmicos e luz de presença que apaga
  devagar. Os controlos já não «saltam» para trás quando se mexe neles.
- A configuração da fita que já existe mantém-se depois de atualizar.

## [9.236] - 2026-11-24

### Fixed

- The LED strip reported itself to CloudIO as "led" on every device. The
  cloud looks features up by id across all devices, so a second strip
  anywhere would have taken over the first one's cloud feature. Its cloud
  id is now "<chipId>led", like every other feature, and its cloud command
  and status topics follow. The panel, local MQTT and Home Assistant keep
  "led". CloudIO renames the existing feature on the first sync, so its
  name, favourite and order are kept.

### Para testers

- **Fita LED na Alexa**: depois de atualizar, a fita aparece na Alexa como
  um dispositivo novo. Diz «Alexa, descobre dispositivos» e apaga a entrada
  antiga, que deixa de responder.

## [9.235] - 2026-11-24

### Fixed

- The ESP32-C6 irrigation images of 9.233 and 9.234 were 672 and 688 bytes
  larger than their OTA slot, so every irrigation controller refused the
  update ("Not Enough space"). Boards on firmware older than 9.225 then stayed
  on "updating" until their power was cut. The irrigation build now drops the
  C++ unwind tables nothing uses (`-fno-exceptions`): the image goes from
  1,835,936 to 1,698,272 bytes. Both oversize images were withdrawn from the
  server, and irrigation controllers were offered 9.232 meanwhile.
- PlatformIO's "Flash: x% used" does not measure the `.bin` a device
  downloads, which is how this went unnoticed. The release workflow now
  checks every image against its partition table's OTA slot
  (`tools/check_app_size.py`). It fails on overflow and warns below 32 KB of
  headroom.
- ESP32 family: if the web server does not listen again after a failed
  update, the board records the error and restarts, instead of staying
  without a panel. The ESP8266 already did this.

### Para testers

- **Controladores de rega C6 voltam a atualizar**: as versões 9.233 e 9.234
  não cabiam na memória e a atualização falhava. Nas versões antigas ficava
  parado em «a atualizar» até desligar a placa. A 9.235 cabe com folga.

## [9.234] - 2026-11-24

### Fixed

- The panel was slow to open for the first ~15 s after boot. The CloudIO
  sync gave up whenever the configuration lease was busy, which at boot is
  most of the time, and re-requested the whole sync. That meant dozens of
  retries a second and, after a 204, a new HTTPS POST each time: ten in ten
  seconds. The panel's first load waited for the same lease. The sync now
  waits up to 300 ms for the lease. On a XIAO ESP32-C6, the first 40 s went
  from 10 POSTs and 33 deferred snapshots to 1 POST and none. ESP8266
  behaviour is unchanged.

### Para testers

- **Painel disponível mais cedo depois de ligar a placa**: nos primeiros
  segundos a placa já não fica ocupada a repetir pedidos à cloud, por isso o
  painel abre logo. Nas placas ESP32, C3 e C6.

## [9.233] - 2026-11-24

### Added

- Wi-Fi setting "Antena (XIAO ESP32-C6)", offered on C6 builds only. The
  XIAO routes its radio through an RF switch (GPIO3 powers it, GPIO14 picks
  the ceramic antenna or the U.FL connector) that our DevKitC-1 builds never
  drove. Options:
  - "não gerir", the default, for every other C6 board;
  - "interna";
  - "externa".

  The setting is applied before the radio starts. While it is managed,
  GPIO3/14 are reserved. On the bench, "interna" took a XIAO from -86 dBm at
  1 Mbps to -69 dBm at 25-68 Mbps.

### Fixed

- `<name>.local` took five seconds to resolve on a Mac. The device had no
  IPv6 address and answered the AAAA question with its A record. C6 builds
  now take a link-local IPv6 address on every connection, and the lookup
  drops to a few milliseconds.
- The captive portal answers only clients of the device's own access point.
  The library filter it used treated every IPv6 connection as an AP client,
  so with IPv6 on, any device on the LAN would have reached the portal with
  no password. Caught on the bench before any release carried IPv6.
- The panel and the cloud now see each build's own OTA variant as "mcu". A
  NanoC6 or generic C6 reported "ESP32-C6" and was pointed at the irrigation
  image when looking for updates.

### Para testers

- **Painel mais rápido no Mac**: abrir pelo nome (`nome.local`) deixa de
  demorar 5 segundos em cada página. Nas placas C6.
- **XIAO ESP32-C6 com sinal fraco**: em Rede → Wi-Fi há agora a opção
  **Antena**. Escolhe «interna», ou «externa» se tiveres antena ligada ao
  conector U.FL. A placa reinicia ao guardar. Noutras placas C6 deixa em
  «não gerir».
- Contadores de água e placas C6 genéricas deixam de ver a versão da rega
  como «atualização disponível».

## [9.232] - 2026-11-24

### Added

- Nooploop TOFSense laser rangefinder (DFRobot SEN0337) over UART: distance in
  millimetres, 1 cm to 5 m. The sensor stores its own baud rate and can change
  it, so the driver searches for it and locks on the first frame with a valid
  checksum.

### Fixed

- Every build now updates from an image of its own. The OTA variant decides
  the image a device is handed, and builds with different pins were sharing
  one:
  - the C6 water meters asked for `ESP32-C6`, the irrigation image;
  - the C3 meter asked for the ESP8266 meter's image;
  - the 4 MB ESP32 got the 8 MB image.

  New variants: `ESP32-4M`, `ESP32-C3-HAN`, `ESP32-C6-GENERIC` and
  `ESP32-C6-NANO`. The irrigation controller keeps `ESP32-C6`.
- The browser installer's C3 image had its bootloader at 0x1000, the classic
  ESP32's offset. The C3 reads it from 0x0, so that image never booted. The
  offset is now chosen per chip.

### Para testers

- **Novo sensor:** o laser de distância TOFSense, ligado por UART. Mede de
  1 cm a 5 m.
- **Instalar pelo browser** (cloudio.bhonofre.pt/flash): escolhes primeiro a
  família do chip e depois a versão. Já há firmware genérico para ESP32 de
  4 MB, ESP32-C3 e ESP32-C6.
- **Se gravaste um ESP32-C3 pela página antes de hoje**, a placa não arrancava.
  A imagem já está corrigida: grava outra vez.

⚠️ **Contadores de água em ESP32-C6 e contadores HAN em ESP32-C3:** a
correcção só vale depois de a placa já ter esta versão. **Grava-os por cabo
ou pela página**. Pela actualização automática, um C6 de água ainda receberia
a imagem da rega.

## [9.231] - 2026-11-03

### Fixed

- An ESP32-C3 asked the update server for the plain ESP32 image and was given
  it: a build for a different architecture, nearly twice its app partition.
  Two separate places were wrong. The config payload worked the chip out a
  second time with only the C6 special-cased, so a C3 called itself "ESP32" --
  it now uses currentMcuName(), which already knew better. And the firmware's
  own auto-update URL carried no variant outside the C6 and the HAN build, so
  the cloud fell back to matching on the x-ESP32-version header, where a C3 is
  indistinguishable from an 8 MB ESP32. The comment on the C6 case describes
  this exact trap; the C3 was simply left out of the fix.
- The release now publishes an ESP32-C3 image. Without one the C3 had nowhere
  of its own to update from, which is what made falling back to "ESP32" look
  like it worked.

### Para testers

Se tens um **ESP32-C3** e alguma vez usaste a actualização automática, isto é
para ti: o equipamento pedia a imagem do ESP32 normal, que é de outra
arquitectura e quase o dobro do tamanho da partição. Daí partir tudo.

⚠️ **Importante:** esta versão corrige o pedido, mas um C3 que ainda tenha
firmware antigo **continua a pedir mal** — a correcção só vale depois de ele já
a ter. Num C3 que esteja numa versão anterior à 9.231, **não uses a
actualização automática**: grava por cabo uma vez, e a partir daí fica
autónomo.

Nos restantes equipamentos não muda nada.

## [9.230] - 2026-11-03

### Added

- Header and diagnostic health states now use a consistent left-edge indicator:
  green for healthy, amber for degraded, red for a real connection failure, and
  gray for disabled or unknown. Informational diagnostic cards keep the same
  compact edge structure in neutral gray. Existing status text remains visible,
  and a connected but weak Wi-Fi signal is no longer presented as a red failure.
- Pinout rows now repeat their existing output, input and free category color on
  the left edge, making occupied pins easier to scan without removing the text
  labels or changing pin-assignment behavior.
- Configured light and socket Function cards now show their live state with a
  neutral/green left edge and explicit `DESLIGADO`/`LIGADO` label. SSE events,
  accepted browser commands, and a state-only reconciliation when Functions is
  opened keep the card current even when Safari delays an event; unsaved form
  edits are not rebuilt. Controls without a truthful binary state remain neutral.
- Documented independent topic PRs and shared Unreleased notes so unrelated work
  can continue during review, including dependency and post-merge conflict rules.
- PlatformIO library dependencies are now reproducible: registry libraries use
  exact versions, Git libraries use full commit hashes, and the known moving
  transitive libraries are pinned explicitly for each board family.
- Platform declarations and the release workflow's PlatformIO Core/IntelHex
  build tools are pinned too, so the resolver itself cannot drift silently.
- Every PlatformIO build and the quick project checks now reject floating
  dependency declarations before they can silently change a firmware build.

### Fixed

- A sick cloud no longer takes the device with it. The config sync is a
  synchronous POST, and against a server that accepts the connection and then
  does not answer -- which is what an unwell server looks like, as opposed to
  one that is down and refuses at once -- it ran for up to 51 seconds: three
  HTTPS attempts of twelve, plus backoff, plus a plain-HTTP fallback. It ran
  from loop(), so the web panel, the local MQTT and the actuators all waited
  behind it. With the watchdog asking again every 60 seconds, a device spent
  most of its life unresponsive, and physical switches stopped working because
  of a server somewhere else. On ESP32 the sync now runs on its own task. The
  ESP8266 has one thread and nowhere to move it to, so its budget is capped
  instead: one attempt at six seconds rather than three at twelve.
- A failed sync now backs off -- 1, 2, 4, 8, 16, then 30 minutes -- instead of
  retrying every single minute for as long as the outage lasts. A success
  clears it, so a brief blip still costs one minute.
- A device no longer restarts forever because the cloud is unwell. A cloud MQTT
  transport that does not finish connecting within 30 seconds triggers a
  controlled restart, which recovers a transport stuck on its own but, during
  an outage, happens again on every boot: the device never finishes starting.
  After three in a row it now gives up on the cloud for that boot and runs
  locally, which is what it should have been doing all along. The count lives
  in RTC memory, so it survives the restart it is counting but not a power cut,
  and no flash is written.
- The device log is guarded on ESP32. It is written from the main loop, the
  sensor task and now the cloud task, and two writers racing on the line index
  lose a line and can run it past the end of the buffer.
- Water-meter checkpoints use the persistence result, report failed writes, and
  retain the unsaved-turn count for a later retry instead of reporting success.
- Runtime actuator commands no longer discard atomic-storage failures. The WebUI
  reports when a command was physically applied but its state could not be saved,
  while MQTT, Cloud, GPIO and KNX paths record the source and feature in the
  device log. Unknown actuator requests remain distinct from storage failures.

### Para testers

Esta versão junta tudo o que ficou desde a 9.228, que foi a última que saiu.

**O equipamento deixa de esperar pela nuvem.** Se já tiveste equipamentos a
ficar lentos, com os interruptores a não responder, ou a não arrancar quando a
nuvem está em baixo — era disto. Os botões, o painel e o MQTT local passam a
funcionar na mesma, com ou sem internet, e quando a nuvem está doente o
equipamento tenta cada vez menos vezes em vez de insistir de minuto a minuto.
Deixa também de **reiniciar em ciclo**: ao fim de três tentativas desiste da
nuvem até ao arranque seguinte. Antes reiniciava de 30 em 30 segundos e parecia
morto. Se vires no Registo do equipamento a linha `cloud mqtt: 3 reinicios sem
sucesso, a funcionar so localmente`, é isto a fazer o seu trabalho.

**Sensor de presença LD2420** (o irmão mais novo do LD2410, só em ESP32): já
aparece na lista de funções. Liga-o aos pinos RX/TX — o formulário agora diz
mesmo PINO RX e PINO TX, em vez de PINO e SEGUNDO PINO. Dá presença,
movimento e distância, e entra sozinho no Home Assistant.

**Fita LED com KNX**: num equipamento que só tenha a fita, os comandos KNX não
chegavam. Já chegam.

**O painel mostra o estado ao vivo.** Cada função ganhou uma marca na margem e
a palavra LIGADO/DESLIGADO, e isso acompanha o que fazes na Visão geral sem ser
preciso recarregar a página — coisa que no Safari obrigava mesmo a refrescar.
As cores de saúde no cabeçalho e no diagnóstico passam a ser consistentes:
verde bem, âmbar a coxear, vermelho em falha, cinzento desligado.

**Quando um comando não fica guardado, o painel diz.** Antes, uma gravação
falhada passava em silêncio e parecia que tinha corrido tudo bem.

### Validation

- 142 host tests, all quick project checks, and the ESP8266_DEBUG/ESP32_DEBUG
  build pair passed on the v9.202 base. ESP8266 static RAM is 52,764 / 54,000 bytes, leaving 1,236
  bytes of guard margin.
- Normal command behavior compiles on both targets. The forced storage-failure
  branch is covered by source contracts but was not induced on hardware because
  deliberately exhausting or corrupting LittleFS would be a destructive test.
- Dependency-pin host tests passed, and clean resolution/builds passed for the
  ESP8266 normal/HAN release and debug profiles, ESP32 normal/C3 profiles, and
  ESP32-C6 release/debug profiles. The C6 intentionally retains its separately
  tested Arduino 3.x dependency revisions.

## [9.229] - 2026-11-03

### Added

- Hi-Link LD2420 presence radar (driver 96, ESP32 only). It reads the radar's
  default 115200 baud text output (`ON`/`OFF`/`Range <cm>`) and publishes
  `occupancy`, `motion` and `distance`, with Home Assistant discovery.
- The new-function form labels the UART pins of the LD2410/LD2420 as
  "PINO RX" and "PINO TX" instead of "PINO" and "SEGUNDO PINO".

### Fixed

- LED strip: KNX commands now arrive on units that have only the strip. The KNX
  stack was polled solely from the actuator loop, so on a unit with no KNX
  actuator the bus was never read at all.

### Para testers

Duas novidades.

**Sensor de presença LD2420** (o irmão mais novo do LD2410, só em ESP32): já
aparece na lista de funções. Liga-o aos pinos RX/TX — o formulário agora diz
mesmo "PINO RX" e "PINO TX", em vez de "PINO" e "SEGUNDO PINO", que não ajudava
nada. Dá presença, movimento e distância, e entra sozinho no Home Assistant.

**Fita LED com KNX**: se tens um equipamento que só tem a fita e mandavas
comandos por KNX, eles não chegavam. Já chegam.

## [9.228] - 2026-10-29

### Changed

- The strip's state message now carries its speed, intensity, LED count and
  segment layout, not just the colour, brightness and effect of the first
  segment. The cloud stores that object verbatim and the phone apps read it
  from there, so anything left out of it was something a phone could command
  but never show -- which is why the apps had no segment view to offer.
- Segments are written tighter than the rest of that message: colour as
  [r, g, b] and effect as its index. MQTT_MAX_PACKET_SIZE caps the packet at
  1000 bytes and eight segments spelled out the long way measure 1287. The top
  level keeps its colour object, which the Home Assistant discovery templates
  read r/g/b from. If the budget is ever exceeded anyway the layout is dropped
  rather than the whole message: an oversized publish is discarded in silence,
  and the layout is the one part /ledstate can still be asked for.

### Para testers

Nada muda no equipamento nem no painel: esta versão só passa a contar à nuvem
**tudo** o que a fita está a fazer, incluindo os segmentos. É o que falta para
as apps do telemóvel poderem mostrar e mexer na cor, nos efeitos e nos
segmentos — até agora só conseguiam ligar e desligar.

Vale a pena atualizar já, para que a fita esteja pronta quando a app nova
chegar.

## [9.227] - 2026-10-28

### Fixed

- The LED strip showed up twice under Accessories: once as its own tile, with
  the colour, the effects and the segment editor behind the cog, and once as a
  plain on/off accessory with none of it. 9.225 started describing the strip as
  a LIGHT feature so the cloud could adopt it, but it put that description in
  the panel's payload as well, and the panel already draws the strip from the
  "ledStrip" key. The description now goes only to the cloud, which is the one
  that cannot see the strip any other way. The second tile also carried a cog
  onto the actuator dialog, where the strip would have been edited as if it
  owned a GPIO output.

### Para testers

Se abriste a **fita LED** no painel e viste **dois mosaicos iguais**, era um
erro meu na 9.225: o segundo não tinha cor nem efeitos nenhuns, e a rodinha
dele abria a janela errada. Nesta versão fica **um só mosaico** — o bom, aquele
em que a rodinha abre a cor, o brilho, os 24 efeitos e os segmentos.

Nada mais mudou: o que já estava configurado na fita mantém-se tal e qual.

## [9.226] - 2026-10-28

### Fixed

- The web panel's asset cache-busting version said 9.224 in the 9.225 release:
  platformio.ini was bumped after the panel was last generated. Harmless, since
  9.224 was never released and no browser holds its assets, but wrong.

### Changed

- The imported LED strip's comments are in English, like the rest of the
  project: LedStrip.cpp, LedStrip.h, LedEffects.h and its PC test, plus the
  comments the same work left in CloudIO.cpp, WebServer.cpp, ConfigOnofre.cpp,
  Mqtt.cpp, Actuatores.cpp and the panel's index.js. Comments only — with every
  comment stripped, each file is byte-identical to 9.225, and the minified
  panel bundle does not change at all.

### Para testers

Versão de manutenção, sem nada de novo para experimentar: só arrumação interna
do código e a correção de um número de versão nos ficheiros do painel.

Se ainda não viste a **fita LED**, que saiu na 9.225, é essa que vale a pena
testar — continua tudo igual ao que foi anunciado.

## [9.225] - 2026-10-28

### Added

- The LED strip reaches CloudIO. It joins the features the device reports as
  family LIGHT with driver LED_STRIP, and gets the cloud topic pair the
  actuators get — `<user>/<chip>/light/led/set` and `.../light/led/status` —
  carrying the same JSON the local broker already uses. Once the device is
  adopted, the strip can be seen and driven from the cloud, and Alexa controls
  it there as a colour light: on and off, brightness and colour. Effects and
  segments have no Alexa vocabulary and stay on the device's page and in Home
  Assistant.

### Removed

- The strip's own Alexa support, which emulated a Philips Hue bridge over
  SSDP through Espalexa. Alexa is integrated through the cloud, so the local
  path was a second thing to keep working for no gain. Gone with it: the
  Espalexa dependency in every environment, the persisted "al" flag, the Hue
  entry point in the not-found handler, and the panel's selector.

### Fixed

- A lease contract test anchored on the first `else if (httpCode ==
  HTTP_CODE_OK)` in the cloud sync, which a logging branch had come to match,
  so the contract was being checked against the wrong block and would have
  passed with the lease removed.
- The firmware-update page now confirms success only after the restarted device
  reports a different firmware version or build, then performs a full browser
  reload so the normal login flow and new assets appear without manual refresh.
- A failed automatic update stops the progress indicator and displays the actual
  device error instead of remaining indefinitely on "updating".
- ESP8266 closes port 80 while BearSSL owns the limited heap, preserves a failed
  update message through a controlled recovery restart, and releases captive AP
  resources before starting the full station WebUI, CloudIO, and MQTT services.

### Para testers

Nova funcionalidade grande: **fita LED endereçável** (tipo WLED), nos ESP32,
ESP32-C3 e ESP32-C6. O ESP8266 não a leva — não tem memória.

Cria em Funções → Nova função → Fita LED, escolhe o pino de dados e o número de
LEDs. Depois, na Visão geral, o mosaico liga e desliga e a rodinha abre cor,
brilho, 24 efeitos, velocidade e intensidade. Dá para dividir a fita em até 8
zonas e mexer em cada uma à parte. Tem transições suaves, limite de corrente da
fonte (diz quantos amperes ela aguenta e o firmware baixa o brilho antes de
passar disso) e ajuste de cores, para quando o vermelho sai rosado ou trocado
com o verde.

A fita aparece sozinha no Home Assistant e tem página própria em
`http://<nome>.local/led`, que funciona bem no telemóvel.

**Alexa:** funciona pela nuvem, depois do equipamento estar associado à conta.
Diz "Alexa, descobre dispositivos" e a fita aparece como luz: ligar, desligar,
brilho e cor. Efeitos e segmentos não existem para a Alexa — para isso usa o
painel ou o Home Assistant.

O que convém testar: criar e remover a função, o limite de corrente com a tua
fonte real, as cores depois do ajuste, e a Alexa depois de adotares o
equipamento. Avisem se o vermelho sair trocado: é a ordem das cores, muda-se na
rodinha sem reiniciar.

### Validation

- An intentional ESP8266 HTTPS failure completed without OOM, retained Wi-Fi,
  recovered CloudIO/MQTT, and showed `HTTP error: connection failed` in Safari.
- A real ESP8266 automatic update from a 9.198-labelled candidate to official
  v9.201 restarted successfully, reopened the login page automatically, and
  reported `FW 9.201`.
- 132 host tests and the ESP8266_DEBUG/ESP32_DEBUG build pair passed. ESP8266
  static RAM was 52,332 / 54,000 bytes, leaving 1,668 bytes of guard margin.

## [9.224] - 2026-10-28

### Added

- LED strip on the ESP32-C6 (ESP32C6_IRRIGATION and its debug variant): LED_STRIP define plus the Adafruit NeoPixel library. Untested on the C6 hardware.

### Changed

- The LED strip is no longer offered under New feature on firmwares that do not include it (the ESP8266 has no memory for it): the firmware now reports ledSupport and the panel hides the option. The ESP8266 builds never contained the strip code; this only removes the dead option and the chance of trying to create it.

## [9.223] - 2026-10-27

### Added

- Alexa start-up guard: the marker /alexa.try exists while the Alexa emulation is starting; if the device restarts by panic or watchdog before a minute has passed, the next boot switches Alexa off and says so in the device log and in the strip dialog, instead of restarting in a loop. Alexa now starts only after 15 s of uptime.

### Fixed

- LED strip settings that are not sliders (Alexa, LED count, segments, colour order, gamma, transition, current limit, KNX) are now written to flash at once instead of 3 seconds later, so they are no longer lost if the device restarts right after. The Alexa option also had a race in the panel that could show it as off right after switching it on.

## [9.222] - 2026-10-26

### Added

- Alexa through Hue emulation for the LED strip (Espalexa library, Hue "extended colour light"): switch it on in the strip's dialog under Alexa, then ask Alexa to discover devices. Local, no cloud; on/off, brightness and colour only (no effects or segments). The web server's not-found handler now offers unknown requests to the Alexa emulation first.

## [9.221] - 2026-10-25

### Changed

- Cloud presence: the log now says when the retained presence message could not be published (AsyncMqttClient::publish returned 0), instead of always reporting it as sent.

## [9.220] - 2026-10-25

### Changed

- The cloud presence message (retained "1" on the available topic) is now renewed every 5 minutes while the cloud link is up, instead of once when it opens. If the server loses the retained message, the cloud panel no longer shows the device offline until its next reconnect.

## [9.219] - 2026-10-24

### Added

- Manual firmware upload (Firmware > Update by file) now writes its failures to the device log with the Update error code and the byte count: device busy, Update.begin failed, write failed, or final verification failed. The panel only said that the upload failed.

## [9.218] - 2026-10-24

### Changed

- The panel header and the Pinout tab now show the real chip (ESP32-C3, ESP32-C6, ESP32, ESP8266) taken from backupVariant. The mcu field is unchanged: it still names the OTA folder and is what the cloud receives, so a C3 keeps reporting ESP32 there.

## [9.217] - 2026-10-24

### Added

- The device log (panel, Diagnostics) now records the cloud: the server's answer to each sync (200 / 204 not adopted / failure), the cloud MQTT link coming up and going down with the disconnect reason, and the presence message. Before, the panel text promised cloud events but none were written, so a cloud problem left no trace without a USB cable.

## [9.216] - 2026-10-24

### Fixed

- ESP32-C3 builds (ESP32C3_LED_DEBUG/RELEASE) now have their own pin table, selected by the new ESP32C3 define. They used the classic ESP32 table: the Smart Bus on GPIO32/33 and selectable pins up to 27, none of which exist on a C3 (GPIO 0-21, with 12-17 on the SPI flash). The boot-time I2C scan now uses GPIO6/7 and the panel only offers 0-5, 10, 20 and 21. ESP32C3_HAN is unchanged.

## [9.215] - 2026-10-24

### Added

- Addressable LED strip (WS2812/WS2813/WS2815) as a feature: Features > New feature > "Fita LED" with name, GPIO and LED count. An Overview tile switches it on and off; its gear opens a dialog with colour, brightness, effect, speed, intensity, LED count, up to 8 segments, smooth transitions, a supply current limit and colour order, gamma and white balance.
- 24 effects, KNX on/off with state feedback, MQTT and Home Assistant discovery for the whole strip. ESP32 and ESP32-C3 only; the GPIO is reserved so no other feature can take it.
- New environments: ESP32_4M_DEBUG/RELEASE (4 MB flash) and ESP32C3_LED_DEBUG/RELEASE (access-point provisioning, two OTA slots).

### Changed

- Web panel assets ship pre-generated (SKIP_HTML_CONVERT on by default), so building needs no Node.js. The generated files are not minified.

## [9.202] - 2026-08-31

### Added
- **Water meters are now a feature: an inductive pickup on the meter's own rotating
  target, read by an LDC1612 over I2C.** It is the same principle Itron's own Cyble
  module uses — "detection is by change of induction", in their words — so it works
  through a sealed cover, is immune to magnets, and needs no cooperation from the
  water company. Validated on an Itron Aquadis+ before being written: 48 turns
  counted against 56 litres on the meter's own register.
- Publishes litres and flow, and reaches Home Assistant as two entities: the total
  with `device_class: water` and `state_class: total_increasing`, which is what puts
  it in the water dashboard on its own with daily and monthly consumption, and the
  flow as `volume_flow_rate` in L/min.
- The panel takes the meter's current reading in m³ and the litres-per-turn from the
  meter's face. The coil counts turns of a target and cannot know what ran through
  before it was fitted, so that number is typed in once — and it is written to flash
  at the end of each draw, not once per litre, because flash wears out and a meter is
  meant to keep counting for years.

### Notes on what was measured
- Thermal drift on this meter reached 84,000 counts over two seconds against a
  1,400-count signal, so the driver subtracts a ten-second average and works on the
  residual. Judged against a fixed baseline instead, the drift alone counted 1,638
  litres in a minute that used none.
- The trigger compares the residual with its own amplitude. Comparing the raw value
  with the slow average — the obvious first attempt — lost one turn in seven, because
  a shallow cycle riding on a moving average never reaches a fixed offset from it.
- Accuracy at maximum flow was 86% with the coil hand-held over the target. A coil
  made to fit the target would raise the margin considerably; the signal is 1,470
  counts out of 43.9 million, which works but leaves little room.

### Para testers
- **Já se pode ler um contador de água.** Precisa de um sensor LDC1612 no I²C e de
  uma bobina encostada ao contador, sobre o alvo — nos Itron Aquadis+ é o círculo
  marcado na face, onde encaixaria o módulo da Itron.
- Escreve-se a leitura actual do contador no painel (em m³, com os dígitos vermelhos)
  e os litros por volta, que estão impressos na face — no Aquadis+ é **HF 1L**.
- Em Home Assistant aparece sozinho no **painel de água**, com consumo diário e
  mensal, sem configurares nada.

## [9.201] - 2026-08-28

### Added
- **ESP8266 builds now have an evidence-based static-RAM release gate.** Normal
  and HAN release/debug profiles measure `.data + .rodata + .bss` directly from
  the linked ELF, report their byte margin and change from the reviewed v9.200
  baseline, and refuse to publish a candidate above the configured ceiling.
- The release workflow repeats the guard explicitly in CI. Budget validation is
  also part of the quick project checks, with host tests covering configuration,
  ELF parsing, pass/fail boundaries, publication ordering, and CI wiring.

### Validation
- v9.200 baselines: 47,780 bytes (`ESP8266_RELEASE`), 47,796 bytes
  (`ESP8266-HAN_RELEASE`), 52,188 bytes (`ESP8266_DEBUG`), and 52,204 bytes
  (`ESP8266-HAN_DEBUG`). Release ceilings are 50,000 bytes and debug ceilings
  are 54,000 bytes; both would reject the known v9.198 OTA regression builds.
- Static RAM remains an early warning only. Changes affecting RAM or network
  lifecycles still require automatic HTTPS OTA on real ESP8266 hardware because
  an ELF cannot measure runtime heap fragmentation.
- Verified here before merging: the guard passes the four protected builds with
  measured margin, and a ceiling set one byte below the real figure fails the check
  with exit code 1 — before the release workflow renames or uploads anything.

### Para testers
- **Nada de novo para ver.** Esta versão é uma rede de segurança na fábrica: a partir
  de agora uma alteração que faça crescer a memória fixa dos ESP8266 acima do limite
  revisto **não chega a ser publicada**.
- É a resposta à falha da 9.198, em que o equipamento compilava bem e só depois
  ficava sem memória a meio da actualização segura — o pior sítio para se descobrir.

## [9.200] - 2026-08-25

### Fixed
- **The irrigation entities now have predictable ids in Home Assistant.** They were
  published with bare names — "A regar", "Parar rega" — so Home Assistant made
  `binary_sensor.a_regar` for the first controller and `binary_sensor.a_regar_2` for
  the next, decided by whichever was discovered first. A dashboard cannot be written
  against that. With `has_entity_name` the platform composes "<device> <entity>"
  itself and the ids become `binary_sensor.<device>_a_regar`.
- Only the irrigation entities change. The switches, covers and sensors keep the ids
  they have been in the field with for months; renaming those would break automations
  people already wrote.

### Para testers
- **Quem usa Home Assistant:** as entidades da rega passam a ter nomes prefixados
  pelo equipamento ("Quadro Geral A regar" em vez de "A regar"), o que torna os
  identificadores previsíveis e permite escrever um cartão no painel sem depender da
  ordem em que os equipamentos foram descobertos.
- Se já tinhas automações a apontar para as entidades da rega criadas hoje, os
  identificadores mudam uma vez — as dos interruptores e estores ficam iguais.

## [9.199] - 2026-08-25

### Fixed
- **ESP8266 HTTPS firmware updates no longer run out of memory after v9.198.**
  Before BearSSL starts, the firmware now drains the live WebUI event stream,
  disconnects both MQTT transports, and temporarily releases the 3.5 KB device
  history buffer. A strict heap gate still refuses unsafe attempts cleanly.
- The device history remains available during normal operation and is recreated
  automatically if an update fails and the running firmware resumes.

### Validation
- Two consecutive real-board updates from a 9.197-labelled ESP8266 test build to
  the official 9.198 release completed successfully and rebooted into 9.198. The
  measured pre-TLS reserves were 16,792/12,712 bytes and 16,632/12,296 bytes
  (free heap/largest contiguous block).
- Measured here before merging: ESP8266 static RAM went from 51,284 to 47,748 bytes,
  which is the 3.5 KB the history buffer was holding. The regression came from
  9.198's Home Assistant entities: they grew static RAM until BearSSL could no
  longer allocate its X.509 validator — an update that failed at the last step, on
  the family with the least memory to spare.

### Para testers
- **Os ESP8266 voltam a conseguir actualizar-se sozinhos.** A 9.198 deixou-os sem
  memória a meio da ligação segura: a actualização começava e falhava, ou reiniciava
  o equipamento. Se tens um equipamento assim, esta versão resolve.
- O histórico do equipamento continua disponível como antes — é largado só durante a
  actualização e recriado logo a seguir.
- Sem alterações para ESP32 nem ESP32-C6.

## [9.198] - 2026-08-24

### Added
- **The irrigation now arrives in Home Assistant properly.** A device with valves
  already published them as switches over MQTT discovery, which said whether water
  was flowing and nothing else. It now also publishes, with no add-on, no HACS and
  no custom component:
  - **when each zone closes**, as a `timestamp` sensor. Home Assistant renders a
    timestamp as live relative time, so the dashboard counts down on its own — a
    number of seconds would sit frozen between the device's messages;
  - **"A regar"**, a `running` binary sensor for whether a cycle is going;
  - **a button per program** and a **"Parar rega"** button;
  - **"Setores em simultâneo"**, a `number` from 1 to 5, in the config category.
- The closing-time sensors carry two availability topics with `availability_mode:
  all` — the device has to be reachable *and* the valve has to be open. A closed
  valve has no closing time, and showing the last one would be a dashboard that
  lies.
- The program buttons are re-published whenever the schedule is saved, and a slot
  with no program has its config cleared: the buttons are the programs, so a deleted
  program must take its button with it rather than leave one that waters nothing.

### Changed
- One payload now serves both audiences — `Irrigation::statusJson` — so the cloud
  (for the phone apps) and the local broker (for Home Assistant) cannot describe the
  same garden differently. `notifyIrrigation()` publishes to both, so no caller can
  update half the world.
- `RUN:`/`STOP`/`MAX:` parsing lives in `Irrigation::command`, reached from both
  brokers. `MAX:` persists, or a reboot would undo what someone set from Home
  Assistant. Still deliberately no way to edit the schedule over MQTT.
- New: `clockIsoIn(seconds)`, an ISO-8601 instant **with the UTC offset**. Home
  Assistant rejects a naive timestamp, and without a synced clock no closing time is
  published at all rather than a made-up one.

### Para testers
- **Quem usa Home Assistant passa a ver a rega a sério.** Além dos interruptores das
  electroválvulas, aparecem: a hora a que cada zona fecha (com o HA a fazer a
  contagem sozinho), um sensor "A regar", um botão por programa, um botão "Parar
  rega" e um campo para os setores em simultâneo. Não é preciso instalar nada — vem
  no equipamento e aparece sozinho.
- Se apagares um programa, o botão dele desaparece do Home Assistant também.

## [9.197] - 2026-08-24

### Added
- **The irrigation picture now reaches the cloud**, so the apps can show it. Until
  now only the device's own panel knew about zones and cycles: the cloud carried one
  state string per feature, and irrigation is not a feature — the cycle spans several
  valves and the schedule belongs to none of them. It gets its own retained topic,
  `{user}/{chip}/irrigation/status`, carrying the schedule, the running cycle, and
  the countdown of every open valve. Retained, so an app opened halfway through a
  cycle still sees it.
- `{user}/{chip}/irrigation/set` accepts `RUN:<programId>` and `STOP`. Deliberately
  not the schedule: editing programs over a retained-message channel would make a
  lost message look like a deleted program, and the panel already does that job.
- The device republishes on every valve movement and on every schedule save — a save
  moves no valve, so nothing else would tell the apps.

### Changed
- `Actuator::valveClock` is now the single answer to "how long has this valve got
  left", asked by both readers: `/config` for the panel and the retained message for
  the apps. Two copies of that rule would have drifted apart.
- No change is needed in CloudIO or in the EMQX rules: a phone's ACL is already
  `{username}/#`, so the new topic is reachable the moment the firmware publishes it.

### Para testers
- Nada de novo para ver nesta versão — é a canalização para a rega aparecer nas apps
  do telefone. As apps chegam a seguir.

## [9.196] - 2026-08-24

### Fixed
- **The zone label wrapped onto two lines**, which pushed the tiles out of line with
  each other. "aberta · fecha em 25:41" said in words what the stop glyph and the
  lit tile already say, so the line now carries only the time: "fecha em 25:41", or
  "a regar · 9:44" for a zone the cycle is watering.

### Para testers
- O tempo debaixo do botão já não parte para duas linhas.

## [9.195] - 2026-08-24

### Added
- **Each zone is now a dial that empties while it waters.** The zone tiles had a
  text button and a number that only moved when the panel re-read the device. They
  now carry a ring around a play/stop button — the ring drains as the time runs out
  and the label counts down in minutes and seconds, the way the Shelly app does it.
- An open valve is always on a clock: the program's minutes while a cycle waters it,
  its own `autoOff` otherwise — the main loop has always enforced both. `/config`
  now reports `secondsLeft` and `totalSeconds` per valve so a panel can draw the
  proportion instead of inventing it, and the panel counts the seconds down locally
  between reads so the ring moves every second rather than every poll.
- Pressing the dial starts the countdown immediately, from the program's minutes for
  a zone in a cycle or from `autoOff` for one opened by hand, instead of waiting up
  to fifteen seconds for the device to be asked again.

### Changed
- The tick no longer rebuilds the zone tiles. It sets the ring's offset and the
  label's text, so the button cannot be replaced under the finger pressing it —
  the same reason the status card stopped being redrawn every second in 9.193.

### Para testers
- **Os setores passaram a ter um botão redondo com o tempo a andar à volta**, como
  na app da Shelly: ▶ para abrir, ■ para fechar, e o anel vai-se esvaziando enquanto
  rega. Ao lado diz quanto falta, em minutos e segundos.
- Vale para os dois casos: numa zona que faz parte de um programa conta os minutos
  do programa; numa que abras à mão conta os 30 minutos de fecho automático (ou o
  que tiveres configurado nessa válvula).

## [9.194] - 2026-08-24

### Fixed
- **Restoring a backup put the irrigation back to one zone at a time.** The restore
  in 9.193 rebuilds the irrigation object field by field, and a field it does not
  know about is a field it drops — so a restore quietly reconfigured the water
  pressure, which is the one thing a restore must never do. It now carries
  `maxConcurrentZones` (validated 1-5), and a backup taken before the setting
  existed keeps whatever the device is set to instead of resetting it.

### Announced late
- 9.193 also shipped two features merged from pull requests #132 and #133 that were
  missing from its notes: **exporting the configuration to a JSON file** and
  **restoring one back**, both in SISTEMA. The copy never contains passwords, and a
  restore refuses a file from a different kind of equipment.

### Para testers
- **Já podem guardar e repor a configuração do equipamento** (SISTEMA → CÓPIA DE
  CONFIGURAÇÃO). A cópia sai sem palavras-passe nenhumas e só entra num equipamento
  da mesma variante. Isto veio na 9.193 e faltou dizer.
- Corrigido: repor uma cópia punha os setores em simultâneo de volta a 1. Agora a
  cópia leva esse valor e reposto fica como estava.

## [9.193] - 2026-08-24

### Added
- **How many sectors water at the same time is now a setting, 1 to 5.** One zone at
  a time was a property of the installation written into the firmware: a feed that
  comfortably supplies three sectors was watering them one after another for no
  reason, and there was no way to say otherwise. The limit lives in the schedule
  (`maxConcurrentZones`, default one) and is still enforced inside
  `Actuator::changeState` — the single function every command to a valve passes
  through, from a wall button to MQTT to the cloud — so it cannot be bypassed. Over
  the limit, the zone open longest is the one closed, not all of them. A cycle keeps
  as many zones open as the limit allows and starts the next as a slot frees, so
  each zone still waters exactly its own minutes.
- Omitting the field means "leave it as it is", so an `irrigation.json` written
  before this existed, or an app that does not know the field, cannot silently
  reconfigure the water pressure. `running.zone`/`running.secondsLeft` still carry
  the first open zone for anything written before concurrency; `running.zones`
  carries all of them.

### Fixed
- **The irrigation status card no longer rebuilds itself once a second.** The
  countdown redrew the whole card, which now holds a dropdown — so the dropdown shut
  itself under the finger of whoever opened it. Only the countdown line is refreshed,
  and the 15-second poll compares the cycle before redrawing anything. Same class of
  bug as the time field that used to lose focus while being typed into.
- **A program's total no longer claims minutes it does not take.** "Total 33 min, por
  esta ordem" was true only one zone at a time; with three in parallel the cycle ends
  in 15. The summary now says both numbers.

### Para testers
- **Já podes dizer quantos setores regam ao mesmo tempo** — de 1 a 5, no topo do
  separador REGA. O que estiver escolhido é respeitado por tudo: pelos programas,
  pelo botão da parede, pela app e pelo painel. Se abrires mais um do que o limite,
  fecha-se o que estiver aberto há mais tempo.
- Quem não mexer em nada continua com um setor de cada vez, como até aqui. Atualizar
  não altera a configuração de ninguém.
- A conta do programa passou a dizer a verdade: "33 min de rega em 15 min, até 3
  setores ao mesmo tempo".
- Corrigido: a lista dos setores fechava-se sozinha enquanto se escolhia, porque o
  cartão se redesenhava a cada segundo.

## [9.192] - 2026-08-23

### Changed
- **Virtual switches no longer sit among the accessories.** A virtual switch drives
  no output of its own — it is a wall button that commands other relays over KNX —
  so a tile for it offered a switch whose state reflected nothing in the house. The
  dashboard leaves them out; they stay in FUNÇÕES, where they are configured, and in
  the pinout, where their input is spoken for. CloudIO already filtered them from
  what it serves the apps (`isNonVirtual()` in DeviceDto), so this closes the gap on
  the device's own panel.

### Para testers
- **Os interruptores virtuais deixaram de aparecer na lista de acessórios.** Não
  comandam nada por si — servem para acionar outros — e o cartão deles mostrava um
  estado que não correspondia a nada. Continuam visíveis em FUNÇÕES, para os
  configurares.

## [9.191] - 2026-08-22

### Fixed
- **No ESP32-C6 could ever update over the air.** The release job picked the OTA
  application image with `find -name 'Firmware_*.bin' -print -quit`, and the C6
  build emits a merged bootloader+partitions+app image next to the application one.
  It picked the merged file, so OTA published a bootloader as if it were an
  application: the device downloaded it, wrote it into the OTA slot, and then
  refused to boot it — "Could Not Activate The Firmware", after a progress bar that
  reached 100%. Every C6 release from 9.180 to 9.190 shipped that way. The
  selection now excludes `*.factory.bin`, and the job fails outright rather than
  publishing one, because the failure was invisible on the publishing side.

### Para testers
- **A atualização automática no OnOfre Rega estava a servir a imagem errada** e
  falhava sempre no fim, com "Could Not Activate The Firmware". Corrigido: a partir
  desta versão o botão de atualizar funciona no C6.
- Para chegar a esta versão ainda é preciso instalar por USB uma última vez, em
  cloudio.bhonofre.pt/flash/ — o equipamento não se consegue atualizar sozinho para
  a correção da própria atualização.

## [9.190] - 2026-08-21

### Added
- **The device keeps its own short log, readable from the panel.** Diagnosing what
  a tester reports has meant asking for a USB cable, and by then the boot being
  described is gone — everything written with ArduinoLog goes to Serial and is
  compiled out of release builds. This is the opposite trade: a handful of lines
  that always exist, in a fixed-size RAM ring (40 entries on ESP8266, 80 on ESP32),
  served as plain text at `GET /logs` and shown in Diagnostics with a copy button.
  Deliberately not the debug log: boot and reset reason, Wi-Fi up with SSID,
  channel, RSSI and IP, Wi-Fi down, access point created, MQTT connected, update
  requested/failed/written, a zone opening, and a cycle skipped for rain. Plain
  text because it exists to be pasted into a message.

### Merged
- #129 save notifications moved somewhere they can be seen, with a dismiss button
  and errors that linger longer than successes.
- #130 ESP8266 HTTPS firmware updates, which were failing with HTTP -1 after the
  OTA endpoint moved to HTTPS: bounded BearSSL buffers negotiated with the server.
- #131 the header shows an available firmware version beside the installed one.

### Para testers
- **O equipamento passou a guardar um registo próprio**, no separador Diagnóstico,
  com um botão para copiar. É isso que interessa colar quando reportam algo — já
  não é preciso cabo USB.
- **Nos equipamentos ESP8266 a atualização automática voltou a funcionar** (falhava
  com erro -1 desde que o servidor passou a HTTPS).
- O cabeçalho mostra agora a versão disponível ao lado da instalada.
- As mensagens de gravação aparecem num sítio visível, e os erros ficam mais tempo.

### Fixed
- **ESP8266 automatic HTTPS updates no longer fail from BearSSL memory
  exhaustion.** Negotiated TLS buffers and separate memory guards keep OTA
  within the device's measured heap limits, while low-memory CloudIO startup
  safely uses its existing HTTP fallback instead of risking an OOM restart.
- **Automatic-update progress no longer implies unobserved byte progress.** The
  WebUI shows an accessible moving indicator while the device downloads and
  installs, bypasses stale browser caches after reboot, and reaches 100% only
  after confirming the new firmware version.
- **ESP8266 OTA failures expose the BearSSL error detail** instead of reporting
  only the generic HTTP connection error.
### Validation
- `ESP8266_DEBUG`, `ESP8266-HAN_DEBUG`, and `ESP32_DEBUG` builds pass.
- An ESP8266 test device upgraded automatically over HTTPS from a local 9.186
  build to official 9.188 and returned to Wi-Fi without manual browser refresh.
- The untouched Safari page confirmed 9.188 and displayed the completed 100%
  progress bar.

## [9.189] - 2026-08-21

### Fixed
- **The Wi-Fi radio was being configured before it existed.** `setupWiFi()` opened
  with `WiFi.setSleep(false)` — the first Wi-Fi call in the function, so the driver
  was not initialised and the call did nothing. Modem sleep therefore stayed at its
  default, which is what a weak signal that slowly improves looks like. The boot log
  from a C6 said it out loud a few lines later: `reloadWiFiConfig()` calls
  `jw.disconnect()`, and that returned `ESP_ERR_WIFI_NOT_INIT` at 75 ms.
  `jw.enableSTA()` only sets a flag inside JustWifi, so it could not be relied on
  to bring the radio up. `WiFi.enableSTA(true)` now runs first, and the sleep
  setting is asserted again on connect, because JustWifi's disconnect drops STA and
  a reconnect can restore the default.

### Para testers
- **O sinal Wi-Fi fraco nos primeiros minutos, no OnOfre Rega.** A configuração do
  rádio estava a ser feita antes de o rádio existir, e a instrução que evita o modo
  de poupança não chegava a ser aplicada. Corrigido.
- Quem reportou isto: vale a pena reiniciar o equipamento depois de atualizar e ver
  se o sinal aparece logo bom, em vez de melhorar ao longo de minutos.
## [9.188] - 2026-08-21

### Changed
- Development baseline synchronized through upstream release 9.187.
- **Available firmware is visible in the persistent header.** The installed
  version remains a quiet, non-clickable label when current. When a newer
  version exists, the header uses the same lime treatment as the update button
  and opens System -> Firmware; a failed release check is shown in amber.

### Fixed
- **ESP32-C6 Smart Bus pins can no longer be assigned to features.** GPIO6 and
  GPIO7 are the fixed SDA/SCL pins on this target and are removed from the
  configurable pin list. Stored actuator mappings are validated before setup so
  legacy mappings to reserved pins remain inactive instead of being driven.
- **Foreground Web requests can no longer starve behind feature loops.** A
  bounded handoff makes periodic actuator and sensor loops yield to a waiting
  request, while the WebUI retries short 409/BUSY responses instead of exposing
  transient lease contention to the user.
- **Web authentication no longer contends with live feature work.** API
  credentials are captured before feature tasks start and remain immutable for
  the boot. Credential edits use the controlled-restart path before the new
  snapshot becomes active.

### Validation
- `ESP8266_DEBUG`, `ESP32_DEBUG`, and the isolated
  `ESP32C6_IRRIGATION_DEBUG` build pass with the follow-up changes.
- On an ESP32-C6-DevKitM-1, captive provisioning, repeated two-tab WebUI
  navigation, name-only saving, actuator control, rejected duplicate mappings,
  and controlled pin remapping were exercised. The test exposed GPIO6/7 as
  fixed Smart Bus pins; the corrected firmware removes them from feature
  selection and rejects legacy stored mappings before actuator setup.
- One earlier uncaptured C6 stress run ended in a task-watchdog reset. It did not
  recur during the recorded two-tab run, but its task/backtrace was lost and the
  cause remains unconfirmed.

### Para testers
- **No OnOfre Rega, os pinos 6 e 7 deixaram de estar disponíveis** — são do barramento
  fixo e usá-los partia o equipamento. Configurações antigas que os usassem são
  recusadas.
- **O painel deixou de dar erros esporádicos** ao gravar ou comandar com dois
  separadores abertos.
- A password do painel só passa a valer depois de reiniciar, e o equipamento reinicia
  sozinho quando a mudas.


## [9.187] - 2026-08-21

### Changed
- Development baseline synchronized through upstream release 9.186.

### Fixed
- **Captive Wi-Fi repair preserves an installed template.** Browsers submit the
  hidden template field even when a configured device only needs new Wi-Fi
  details. That field is now ignored in recovery mode, so saving the network
  no longer fails or replaces the device's existing functions; first setup
  still validates an explicitly selected template.
- **A name-only save no longer restarts DHCP devices.** The configuration API
  reports the live DHCP lease for diagnostics, but the panel was sending that
  address back as a static-IP edit. DHCP saves now omit and ignore those static
  fields, so unrelated metadata changes do not restart the network.
- **Irrigation controls use the released backend routes.** The WebUI now calls
  `/irrigation-run` and `/irrigation-stop`. The v9.186 slash-path compatibility
  aliases remain available for already-open panels and use the same protected
  action handlers.
- **Automatic OTA no longer mistakes a lost connection for success.** The panel
  confirms an update from the reported result or a changed firmware version;
  an unavailable device remains unconfirmed and cannot produce a false green
  success message.
- **Live wiring edits are validated before hardware state changes.** `POST
  /config` validates the proposed final pin map, electrical roles and pin counts,
  then returns stable result codes for malformed requests, invalid pins, topology
  mismatches, conflicts and busy state. Changes that require hardware
  reinitialization make the affected feature inert and queue a controlled restart
  only after the HTTP response closes.
- **Sensor drivers now enforce their input topology.** Driver-specific pin counts
  and roles are checked during configuration, and runtime guards fail closed
  before malformed sensor input arrays can access a GPIO.
- **Feature configuration is serialized across execution contexts.** A
  non-blocking access lease coordinates the feature loops with Web, template,
  MQTT, irrigation and OTA operations; competing work reports busy or retries
  instead of racing live vectors and configuration strings.
- **Failed OTA attempts release their resources.** Manual uploads track ownership
  per request and abort/release on failure or disconnect. Automatic OTA restarts
  the Web server after failure or no update, and queues a device restart only
  after a successful replacement.
- **Cloud and Wi-Fi callbacks defer shared-state work to the main loop.** Cloud
  MQTT events and bounded complete commands are staged for main-loop handling,
  the watchdog ticker only signals pending work, and retained Cloud credentials
  plus Wi-Fi configuration use protected snapshots or deferred commits.
- **Unsafe configuration restore is disabled.** The old export omitted secrets,
  dropped sensors, regenerated actuator IDs and bypassed the new pin preflight.
  Export now identifies itself as a non-secret diagnostic snapshot until a
  complete, versioned and server-validated restore format is implemented.
- **Configuration files keep their previous known-good copy on write failure.**
  Device and irrigation JSON are written to a size-checked temporary file and
  then renamed over the target without deleting it first. Configuration,
  feature-creation, captive-provisioning and irrigation schedule save failures
  return HTTP 507 and restart into the previous stored configuration instead of
  reporting an undurable change as successful.
- **Garden valves cannot reopen from a stored runtime state.** Valve state is
  forced OFF during setup and serialized as OFF, while the live scheduler and
  wall button can still operate it after boot.
- **Replacing an irrigation schedule closes its old active valve first.** The
  previous code replaced the program list before stopping a running cycle, so a
  removed or reordered zone could lose its only reference while still open.
  Malformed whole-schedule payloads are now rejected before changing the active
  cycle or the in-memory program list.

### Validation
- Flashed the pre-v9.186-rebase `ESP8266_DEBUG` 9.186-dev build to the
  USB-powered test board and completed configured-device captive Wi-Fi repair.
  The POST was stored, the response was followed by a software restart, and the
  device returned to station mode.
- The WebUI retained both existing switch functions and their original pin map;
  Cloud connectivity recovered and both test switches operated ON and OFF.
- The rebased 9.187-dev head, live pin remapping, OTA recovery, ESP32 hardware,
  and C6 hardware remain open validation items and are not claimed by this bench
  test.

### Para testers
- **Alterações de configuração passaram a ser validadas antes de mexer no
  equipamento.** Uma configuração inválida é recusada em vez de deixar o
  equipamento num estado a meio.
- As gravações em disco passaram a ser atómicas: uma falha de energia a gravar já
  não deixa o ficheiro corrompido.
- Depois de arrancar, as válvulas de rega ficam sempre fechadas.


## [9.186] - 2026-08-20

### Fixed
- **The 9.184 fix did not reach anyone with the panel already open.** Renaming the
  action endpoints only helps a browser that reloaded the page: a firmware update
  does not reload an open tab, so a device on the new build was still being driven
  by the previous panel, calling `/irrigation/run` and `/irrigation/stop` — which
  the schedule handler kept claiming, deleting programs on a run and failing on a
  stop, exactly as before. Both old paths are now registered ahead of it and point
  at the right code. Verified in the simulator: all four paths answer 200, keep the
  programs, and stop clears the cycle.

### Para testers
- **O "Parar rega" e o "Regar agora" já funcionam mesmo sem recarregar a página.**
  Na 9.184 a correção só valia depois de recarregar o painel, e um separador aberto
  continuava a usar o antigo.
- Se ainda tiveres o painel aberto de antes, um recarregamento normal (F5) não faz
  mal, mas já não é obrigatório.

## [9.185] - 2026-08-20

### Added
- **An over-the-air update now shows what it is doing.** The device answered the
  request immediately and did the work in its main loop, so the panel knew nothing
  after asking: a failed update and a dead button looked identical, which is how it
  was reported. The device keeps the progress and, on failure, the reason from
  `getLastErrorString()`; `/config` reports it as `ota`, and the panel follows it
  with a bar and shows the error instead of staying silent. Losing the device
  mid-update is treated as the successful ending it usually is, since a device that
  finishes reboots.

### Changed
- The Telegram announcement now prefers a `### Para testers` section from the
  changelog entry when there is one. The channel is read by testers and the
  changelog is written in English for the repository; keeping the Portuguese
  summary in the same file means it cannot drift away from the entry it describes.

### Para testers
- **O botão de atualizar já mostra o que está a acontecer** — barra de progresso e,
  se falhar, a razão em vez de silêncio.
- As mensagens deste canal passam a ser escritas em português.

## [9.184] - 2026-08-20

### Fixed
- **"Regar agora" was deleting every program, and "Parar rega" always failed.**
  AsyncWebServer matches a plain URI as "exact, or prefix with a trailing slash",
  and the handler for `/irrigation` — the one that replaces the whole schedule — is
  registered before the actions, so it answered `/irrigation/run` and
  `/irrigation/stop` as well. A run request carries no `programs` key, so the
  schedule parsed as empty and was written to flash that way; a stop request
  carries no body at all, which is why the panel reported a failure. The actions
  moved to `/irrigation-run` and `/irrigation-stop`, which cannot be a prefix of
  the schedule path. Reproduced and verified both ways against the simulator.
- This also corrects the diagnosis behind the 9.182 note that said "Regar agora"
  merely *looked* like it deleted a program. It was deleting it, on the device.

### Notes
- The panel is embedded in the firmware, so both sides move together; nothing else
  called these endpoints yet.

### Para testers
- **O "Regar agora" apagava os programas em vez de os correr.** Corrigido: agora
  arranca o programa e o horário fica intacto.
- **O "Parar rega" dava sempre erro.** Corrigido.
- Se perdeste programas ao carregar em "Regar agora", tens de os criar outra vez —
  foram apagados no equipamento.

## [9.183] - 2026-08-20

### Fixed
- **A valve's wall button did nothing.** `Actuator::setup()` attaches button
  handlers under `if (isLight() || isSwitch())`, and a garden valve is neither —
  while the block right above it, which drives the output, does include valves. So
  commanding a valve worked and pressing its button did not, on a board whose
  template gives every valve a button and whose panel prints its pin. Valves now
  take a momentary press to toggle, matching the PUSH that `driverToInputMode()`
  already reported for the driver.

### Para testers
- **Os botões de parede das válvulas não faziam nada.** Já funcionam: um toque
  alterna a válvula.
- Atenção em bancada: sem sensor de chuva ligado, o equipamento lê "a chover" e os
  programas agendados não arrancam. Desliga "saltar o ciclo se estiver a chover"
  enquanto testas.

### Notes
- Two reports from the test group are still open and are not fixed here: "Regar
  agora" and "Parar rega" doing nothing. Renaming a feature on the same board
  worked, which proves authenticated JSON POSTs reach the device, so the fault is
  in the command path rather than the web server. Waiting on the HTTP status of a
  failing request to tell those apart.
- A rain sensor with nothing wired to it reads as raining (the input is pulled up
  and an open input is HIGH), and "skip the cycle when it rains" is on by default —
  so scheduled programs are skipped silently. Turn that option off while testing on
  a bench.

## [9.182] - 2026-08-20

### Fixed
- **The C6 brought its access point up and then answered 404 to everything.** The
  captive handler declared `canHandle()` non-const, which overrides the archived
  AsyncWebServer fork but not ESP32Async 3.x, where the method is const. The base
  returned false, and since `setupCaptivePortal()` resets the server and leaves
  that handler alone on the AP, the configuration page could not be reached at
  all. Both overloads are now present, the same way the PR before this one had to
  do for `isRequestHandlerTrivial()`.
- **Irrigation: editing a field no longer rebuilds the list it lives in.** Every
  change re-rendered the whole programs section, so the input being typed into was
  replaced — the focus jumped and a half-entered time snapped back. Only the total
  line and the minutes box now update in place.
- **Irrigation: "Regar agora" no longer looks like it deletes the program.** It
  reloaded the configuration afterwards, which threw away unsaved edits, and the
  confirmation resized the button so the second click could land on Remover
  beside it. Running now refuses while there are unsaved changes — the equipment
  runs its own copy by id, so a program it has never been told about cannot run —
  and the two buttons are no longer neighbours.

### Fixed
- Template changes on already-provisioned devices are now validated, queued for
  the main loop, saved, and followed by a controlled restart instead of reporting
  success while leaving the old template active. ESP32 feature readers are
  quiesced before their vectors are replaced.
- Captive-portal credentials are now accepted only from a non-cacheable POST
  submission, so Wi-Fi passwords no longer appear in the request URL. Invalid
  submissions return an error without changing the stored configuration. The
  custom async handler now explicitly parses POST bodies; the full flow was
  validated on ESP8266 from AP discovery through Wi-Fi reconnection.

### Changed
- Added a non-updating dependency audit runner that reports outdated PlatformIO
  packages per configured environment, continues after target-specific failures,
  and documents why available updates still require build and hardware validation.

## [9.181] - 2026-08-19

### Fixed
- **The C6 rebooted at the end of boot, so its access point never came up.**
  `setup()` created the features task with `xTaskCreatePinnedToCore(..., core 1)`,
  and the C6 is single-core: FreeRTOS asserts on `xCoreID < configNUMBER_OF_CORES`
  with assertions enabled, which panics and restarts the board. The task is now
  pinned only where there is a second core to pin it to. The C3 never hit this
  because its target defines `HAN_MODE`, which already took the unpinned branch —
  the condition was the product, not the chip.
  Anyone who installed 9.180 on a C6 should reinstall from `/flash/`.

### Added
- `ARDUINO_USB_MODE` / `ARDUINO_USB_CDC_ON_BOOT` on the C6, as the C3 already had:
  the DevKitC-1's only port is the native USB-Serial/JTAG, so without them `Serial`
  goes to UART0 pins and the board cannot explain itself over the port it is
  plugged in by.
- `ESP32C6_IRRIGATION_DEBUG`: the same image with the logs left in. The release env
  unflags `DEBUG_ONOFRE`, which is right for a product and useless for bringing a
  new board up.

## [9.180] - 2026-08-19

### Added
- **The irrigation controller is a released variant.** The ESP32-C6 build is in
  the release matrix, published as `ESP32-C6` and offered on `/flash/` as *OnOfre
  Rega*. The full-flash image comes from the build's own merged `.factory.bin`,
  which already puts the bootloader at 0x0 — where a C6 expects it, not 0x1000.

### Fixed
- **A C6 would have been offered an ESP32 image.** It reported `mcu: "ESP32"` and
  asked the generic update URL, because the C6 build also defines `ESP32`. Both are
  now variant-aware: it reports `ESP32-C6` and asks for that variant. Nothing was
  at risk in the field — no C6 had ever been published — but the first one to
  auto-update would have flashed firmware for another chip.

### Removed
- **Maker support**, as agreed. The 4 MB pin map and the `ESP32-MAKER-4MB` variant
  are gone from the firmware, and the cloud no longer accepts that variant: any
  device still reporting it stops being offered updates rather than receiving a
  wrong image.

### Notes
- Still not validated on hardware. Nothing has run a real irrigation cycle, and
  *OnOfre Rega* on `/flash/` now makes an unvalidated image installable — worth
  keeping to the test group until a board has watered something.

### Build
- The web panel minifiers are pinned project dependencies (`package.json` +
  `package-lock.json`, both now tracked — they were in `.gitignore`, which is why
  they only ever existed as global installs) instead of `npm install -g`, and
  `tools/html_converter.py` resolves them from `node_modules/.bin` before falling
  back to `PATH`. Their exact output is embedded in the firmware image, so the
  build must not depend on whatever version a machine happens to have; `npm ci`
  from an empty tree reproduces the generated headers byte for byte. Install with
  `npm ci`; a missing tool now says so and names the command. CI uses `npm ci`
  with the npm cache instead of a global install.
- Replaced `html-minifier` with the maintained fork `html-minifier-terser`. The
  original is unmaintained and carries a ReDoS advisory with no fix available,
  which is not something to pin permanently. It takes the same arguments and
  produces byte-identical output for this panel, so the embedded assets match the
  ones already published in 9.179; the old name is still accepted so an existing
  global install keeps working.

### Fixed
- Documented the reproducible ESP32-C6 build failure: the first C6 run after an
  ESP32 build dies in `arduino.py` with `Path(None)` because both platforms
  install as `espressif32` and share one directory, leaving the framework package
  unresolved until the failed run relinks it. Run it again, or isolate the tree
  with `PLATFORMIO_CORE_DIR`. It was previously noted as intermittent and
  uncharacterised.

## [9.179] - 2026-08-19

### Added
- **Irrigation runs on the board.** Up to eight programs, each with a start time,
  the weekdays it runs on, and the minutes to give each zone. The schedule lives
  in the equipment, not in the cloud: watering has to keep working when the
  internet is down, and a cycle half-run because MQTT dropped would leave one
  zone soaked and the rest dry. New in the panel as the REGA tab, which only
  appears on a board that actually has valves.
- **Endpoints:** `POST /irrigation` replaces the schedule (and answers with what
  the device kept, including zones it dropped), `POST /irrigation/run` forces a
  program now, `/irrigation/stop` closes the open zone — on GET as well as POST,
  because stopping the water is the one thing someone may need to do from a phone
  browser bar with a wet lawn and no app. `/config` carries the whole schedule
  plus what is running, so the panel gets it in one read.

### Rules the feature rests on
- Nothing is watered without a synced clock. A scheduler guessing the hour is
  worse than one that refuses to run, and the panel says so instead of looking
  broken.
- A cycle interrupted by a power cut is not resumed on the next boot. Coming back
  at three in the morning to finish a cycle nobody is watching is worse than
  skipping it.
- Rain is evaluated when the cycle starts, not per zone, so a shower halfway
  through does not leave half the garden watered.
- Closing the running valve — wall button, app, cloud, panel — ends the cycle
  rather than reopening the valve under the person who just closed it.
- A valve opened by a program answers to the program's timer, not to its own
  autoOff: the default 30 minutes would otherwise cut a longer zone short.
- Forcing a program by hand ignores its days, its on/off switch, the rain sensor
  and the clock. It is an explicit act.

### Notes
- Programs are stored in their own file, `/irrigation.json`. An update can never
  lose a working configuration because of a key it did not recognise, and a device
  coming from 9.178 simply starts with no programs.
- A program due while another is still running is skipped for that day rather than
  queued; two cycles cannot share the water anyway.
- Not yet validated on hardware: the ESP32-C6 irrigation build compiles and the
  API was exercised against the simulator, but no board has run a real cycle.

## [9.178] - 2026-08-19

### Added
- **The device has a clock.** NTP_SERVER and TZ_INFO had been in the build for a
  long time but were never applied — nothing called configTime(), so the only
  real timestamps came from a HAN meter's own clock over Modbus. It syncs when the
  network comes up, and reports whether it has the time at all: `/config` carries
  `clockSynced` and `clockNow`, and Diagnostics shows them, because a schedule
  that refuses to run must be able to say why.
- **Only one irrigation zone opens at a time.** The supply pressure will not feed
  two. The guard sits in `Actuator::changeState`, which every path goes through —
  wall button, MQTT, cloud, web panel — so it cannot be bypassed; anywhere else it
  would be advice rather than a rule.

### Notes
- Groundwork for schedules that run on the board rather than in the cloud, so a
  watering cycle survives an internet outage. The program model and the state
  machine that walks the zones come next; the cards come after those.
- Settled while designing: no watering without a synced clock, no resuming a
  cycle after a reboot, and rain is evaluated when a program starts rather than
  mid-cycle.
- Not yet exercised on hardware. This is logic that drives relays connected to
  water, so a bench test — five LEDs on the valve pins — should come before it
  reaches a real installation.
## [9.177] - 2026-08-19

### Added
- **An irrigation build for the ESP32-C6 (DevKitC-1).** The C6 exists only in
  Arduino 3.x / IDF 5.x, so it runs on its own platform and leaves the fleet's
  environments untouched. Wiring mirrors the ESPHome unit it replaces — valves on
  GPIO 4/5/2/10/11, buttons on 18-22, rain sensor on 3 — so a board can be
  reflashed without being rewired. The model topped out at four valves, so a
  fifth valve, three more inputs and a rain-sensor pin were added, and the
  irrigation template now builds five zones each bound to its own button.
  Per-zone watering time needed no new code: an actuator's autoOff already
  expires a running output and restarts on each turn-on.
- **Panel: reworked function editor and status layout**, per-function cards with
  count and category, and clearer system sections (#119).
- **Tools: `check_project.py`** for repeatable source and build checks (#121),
  and **`export_firmware.py`** to preserve and promote locally built binaries
  (#120).

### Fixed
- **Cover open/closed was inverted in the device panel.** The firmware counts how
  CLOSED a shutter is (OFF_OPEN=0, ON_CLOSE=100), but the panel printed that
  straight as "% aberto" and filled the slider with it, while the command path
  inverted — so a closed cover read "100% aberto" and what you saw was not what
  you set. The panel now converts once, in both directions.
- **Artefact names no longer break esptool 5.x.** Builds were named
  "Firmware_env_version - date"; esptool 5.x parses its CLI with click and reads
  the lone dash as an option, failing with "Path '-' does not exist". This would
  have broken any platform upgrade, not just the C6.

### Notes
- The C6 environment must be built on its own: PlatformIO cannot hold two
  packages named "espressif32" in one process, so pairing it with an ESP32
  environment fails inside the platform builder. CI is unaffected — one
  environment per job.
- C6 images are not published for OTA yet: the cloud's hardware allowlist and
  the web-flasher chip family still have to learn the new variant.

## [9.176] - 2026-08-17

### Added
- **The firmware section lists every published build for the board and links each
  one for download.** Getting the right `.bin` meant knowing the device's variant
  and hand-building a URL, and handing someone the wrong variant is the one
  mistake here that costs a USB recovery — so the list is filtered to the board's
  own MCU, newest first, with the running version marked. It reads the release
  server's existing `all-versions` and `download` routes; no backend change.

## [9.175] - 2026-08-17

### Fixed
- **`/auto-update` accepts GET**, like `/reboot`, `/load-defaults` and
  `/templates/change` already did. It was the only one registered for POST
  alone, so pasting it into a browser answered 404 — which is exactly what
  someone does when talking a user through an update remotely.

## [9.174] - 2026-08-17

### Fixed
- **A remote UPDATE command was often swallowed.** `isAutoUpdateRequested()`
  cleared the flag as it answered, and `loop()` called it twice per iteration:
  once through `checkInternalRoutines()`, which performs the update, and again as
  a guard deciding whether to skip normal work. When the MQTT command arrived
  after the first call — `loopWiFi()` yields in between, so the async callback
  lands there routinely — the guard consumed the request and the update never
  ran. Pressing the button appeared to do nothing at all. Asking is now
  non-destructive and only the code that performs the update takes the request.

## [9.173] - 2026-08-15

### Changed
- **Sensor cards are measured in accessory tiles.** The sensor grid now shares the
  tiles' column basis, so a card can be sized in whole tiles: a reading with
  units — temperature, humidity, light, distance — and a meter take three, while
  a door, window, motion or rain sensor is one word and keeps one.

### Fixed
- **Accessory tiles all share one height.** A name that wrapped to two lines or a
  cover's slider made its tile taller than its neighbours, leaving the grid
  ragged. Rows stretch to match and the pin line is anchored to the bottom edge,
  so every tile lines up regardless of what it holds.

## [9.172] - 2026-08-15

### Changed
- **Accessories are tiles, not full-width rows.** A switch is a small thing and
  a row per accessory wasted most of the screen; a grid shows a whole
  installation at once, with an icon per type, its state in words, and a green
  tint when on. Each tile carries a cog that jumps straight to that feature's
  settings, highlighted on arrival, instead of hunting a long list.
- **The meter card shows contracted power beside each period's reading**, the
  way the meter's own panel presents them — the pair only means something read
  together. The tariff being billed keeps its traffic light.

## [9.171] - 2026-08-15

### Changed
- **The meter card was rebuilt around what a meter actually reads.** Import,
  meter health and export now lead as three figures side by side, the tariff
  periods carry a traffic light so the one being billed is findable at a glance,
  and the raw instantaneous values follow. It was a flat key/value list before,
  which buried exactly the numbers people open the panel for. A meter card is
  also given two columns: readings carry units and were wrapping mid-value.

### Fixed
- **Binary sensors say what they mean.** A door read "ativo" instead of open or
  closed, and motion and rain showed nothing at all because their payloads were
  never handled. Each driver now gets its own words, matching the values the
  firmware publishes.
- **Cloud status distinguishes three states** — no credentials (never adopted),
  adopted but disconnected, and connected. It previously reported only whether
  credentials existed, so "não configurada" on a working device sent people
  looking for a problem that was not there.

## [9.170] - 2026-08-15

### Added
- **Climate sensors now have compact live history graphs in Overview.**
  DS18B20, DHT11/21/22, and SHT4x readings keep a bounded browser-only history
  with separate temperature and humidity scales, min/max or stable-state
  context, sample timestamps, and a visible newest-reading marker. History
  resets when the page is reloaded and never writes samples to device flash.

## [9.169] - 2026-08-15

### Added
- **The panel announces an available update and offers it in one click**, naming
  the version, as the old panel did. The device only knows its own version, so
  the panel asks the release server; without this nobody discovers that a fix
  exists. Versions are compared component by component as numbers — string
  comparison ranks 9.99 above 9.100.

### Fixed
- **HAN demand-control values reach Home Assistant again.** The meter's registers
  are read as a chain of nine guarded steps, and 9.163 re-enabled `setError()` on
  a failed read to stop a silent meter from resetting the device. That also meant
  a single failed register aborted every later step, so `demandControlT1..T3` —
  the eighth read — silently vanished from the payload and the Home Assistant
  templates found nothing. A miss now costs only its own field; two misses in a
  row still end the pass and pause polling, which is what protects the device.

### Changed
- **Binary actuators can now be controlled from their complete Overview row.**
  The row is a keyboard-accessible pressed button instead of limiting control
  to the small switch graphic, with a green left accent when on and a neutral
  accent when off.
- **The firmware version is visible again in the persistent header.** Device
  name, chip ID, board type, and the running firmware version now stay together
  so the installed build can be identified without opening Diagnostics.

### Fixed
- **Unsaved feature edits now survive Diagnostics refreshes.** The periodic
  diagnostics update no longer replaces locally edited feature data with the
  last configuration stored on the device.
- **Live feature events stay attached after configuration changes.** Event
  listeners are removed and rebound to the current features after loading,
  adding, or saving configuration, so new names and features update without a
  browser reload.

## [9.168] - 2026-08-15

### Fixed
- **Saving worked again.** Moving the save button into the header left it
  disabled with nothing to enable it, so pressing it did nothing at all — a
  changed device or feature name was simply lost. markDirty()/clearDirty() now
  drive the button, and it reports progress on itself instead of writing to a
  status element that the same change had deleted; that write sat outside the
  try block, so it threw before the request was ever sent and left the button
  stuck disabled with no way to retry.

## [9.167] - 2026-08-15

### Added
- **A PZEM v3's accumulated energy can be reset from the panel**, so the counter
  no longer needs the button on the meter itself. `POST /sensors/reset-energy
  {id}` queues the request rather than performing it: the meter sits on a serial
  bus the sensor's loop owns, and reaching for it from the web handler's context
  would corrupt a reading in flight. The reset runs on the next poll and the
  counter reads zero from that reading onwards.

  Only PZEM v3 offers the command, so the endpoint is gated and the panel draws
  the button only on those cards. The HAN is the utility's meter and has no such
  command — asking for one returns 404.

## [9.166] - 2026-08-15

### Added
- **Light and dark themes**, remembered per browser. The panel was dark-only,
  which is unreadable on a phone in daylight next to a distribution board. It
  follows the system preference until told otherwise, and the choice is applied
  before the first paint so the page never flashes the wrong theme. It lives in
  the browser rather than device config: it belongs to whoever is looking, and
  storing it on the device would burn flash for a preference the next browser
  would not share.

### Fixed
- **Manual firmware upload is back.** The rebuilt panel dropped the file upload
  to `POST /update`, which is the recovery path when the cloud cannot be
  reached — the situation the on-device panel exists for. It returns with
  upload progress, the device's own variant named in the warning, and a
  magic-byte check: both ESP8266 and ESP32 images start with `0xE9`, and
  refusing anything else saves a USB recovery after an accidental pick.
- **Configuration restore is back**, alongside export. The exported file again
  carries `backup: true`, which is what makes `POST /config` rebuild features
  instead of editing them — without it an exported file did not restore
  properly. A restore is refused if the file belongs to a different chip.
- **Input mode is editable again** (momentary button vs latching switch). The
  firmware derives an actuator's driver from it on every save, so it decides
  how a wall switch behaves on identical wiring.

### Build
- **The embedded panel is always regenerated.** `run_html_converter` hung off a
  PreAction on `$PROGPATH`, which only fires when a link happens. Changing
  `webpanel/` alone left nothing to recompile, so the link was skipped, the
  converter never ran, and the build reported success while embedding the
  previous panel. CI was never affected — a fresh checkout always relinks — but
  a local build could quietly produce firmware whose panel did not match source.

## [9.165] - 2026-08-15

### Added
- **The on-device web panel was rebuilt.** It is what people reach for when the
  cloud is unreachable, which is exactly when it mattered least before. Five
  tabs — overview, pinout, features, diagnostics, system. The pinout is drawn
  from the board's own pin list, so it never offers a GPIO the firmware would
  refuse, and it names the feature holding each one.
- **Energy meters get a card of their own.** A HAN publishes around twenty
  fields and the panel showed only instantaneous power, dropping voltage,
  tariff and the export reading. Exporting to the grid now reads negative and
  green, matching the cloud panel.
- **Feature wiring is editable.** `ConfigOnofre::update()` re-maps a pin only
  when it is valid for the board and owned by no other feature, and parks the
  pins a feature gives up so no relay stays latched on a GPIO nothing drives.
- **Diagnostics on the local API** — free heap, fragmentation, largest free
  block, uptime, reset reason, sketch size and the board's usable pins.

### Fixed
- **Creating a feature on a pin already in use is refused.** `prepareNewFeature`
  checked only that a pin exists on the board, never that it was free, so a
  second feature could be created on top of the first and both drivers ended up
  on one GPIO. Sensors skipped validation entirely — a bogus pin was accepted
  and surfaced only as a driver that never read anything. Both paths validate
  now and return the new code 5 for a pin already in use.
- **Destructive buttons no longer depend on `confirm()`**, which sandboxed
  frames block silently — the template buttons looked dead — and which is easy
  to misfire on a phone. They ask for a second click on the button itself.

### Notes
- Pin arrays stay optional on `POST /config`: a payload without them leaves the
  wiring untouched, so v9 panels, the mobile apps and restored backups behave
  exactly as before. Updates remain non-destructive to stored configuration.

## [9.164] - 2026-08-15

### Fixed
- **MQTT callbacks no longer read past a payload or reboot on a failed allocation.**
  The CloudIO handler built a variable-length array on an async callback's stack
  from the broker-supplied length (up to MQTT_MAX_PACKET_SIZE) and filled it with
  `strlcpy`, which walks the source looking for a terminator a raw payload need not
  have. It now uses a fixed buffer and copies exactly the bytes received; payloads
  split across packets are ignored rather than acted on as fragments. The local
  broker handler wrote into whatever `malloc` returned — on a fragmented heap that
  is null, and the device rebooted instead of dropping one message.
- **Sensor polling no longer outranks the network stack on ESP32.** The task asked
  for priority 100; FreeRTOS clamps that to the top of the range, which placed it
  above the WiFi and TCP/IP tasks. It now runs at 2, below them.

### Build
- Registry dependencies are pinned to the versions in use (ArduinoJson 7.4.3,
  PubSubClient 2.8, AsyncMqttClient 0.9.0, DallasTemperature 4.0.6, PZEM004T 1.1.5).
  Twelve of eighteen dependencies previously floated, which is how a renamed header
  in an unpinned SHT4x broke every Linux build. The remaining git URLs still track
  their default branch.

## [9.163] - 2026-08-15

### Fixed
- **A silent HAN meter no longer resets the device.** Three defects on the meter
  read path combined into a reboot loop whenever a meter stopped answering,
  which matches the MQTT reconnect flapping seen on HAN units:
  - the clock read filled a six-word array with an `i <= available()` loop,
    writing one element past the end and corrupting the stack
    (`std::array::operator[]` does not bounds-check, so it failed silently);
  - `setError()` was commented out in the first read's error branch, so a meter
    that stopped answering was polled another seven times instead of once, each
    blocking for the full 2 s Modbus timeout;
  - that timeout was a tight spin with no yield, holding the CPU outright — past
    the ESP8266 software watchdog at ~3.2 s, resetting the device and dropping
    its MQTT session.

## [9.162] - 2026-08-15

### Changed
- Web panel API: state-changing routes (`/reboot`, `/load-defaults`,
  `/templates/change`) moved from `GET` to `POST`, with temporary `GET`
  compatibility kept for older clients (#100).
- Web panel now calls its own origin instead of a hardcoded API base URL, so it
  works on whatever address the device is reached at (#93).
- CloudIO config sync: per-attempt timeouts and HTTPS retries with backoff before
  the one-time plain-HTTP fallback, which is still in place for devices whose TLS
  handshake fails (#105).
- Firmware build date exposed in the config/system API payload (#104).
- `WEB_SECURE_ON` enforced on the remaining release profiles, so the on-device web
  panel always requires its credentials (#99).

### Fixed
- Cleared config/sensor compiler warnings: deprecated ArduinoJson `containsKey()`
  replaced with `isNull()` guards, and explicit no-op cases added for ESP32-only
  drivers on ESP8266 (#94).

### Build
- Release builds also produce full-flash images for the browser installer at
  `/flash/` (ESP8266 as-is, ESP32 merged with bootloader/partitions/boot_app0).
- Cross-platform build tooling: the HTML converter and release validator are now
  Python, so builds no longer depend on a bash/macOS-specific toolchain (#108).

### Notes
- Serial-console improvements (boot banner, reset reason, cleaner logs) ship in
  #107 but are compiled out of release builds, which unflag `DEBUG_ONOFRE`.

## [9.161] - 2026-08-14

### Fixed
- **CloudIO watchdog no longer stops permanently on HTTP 204.** When the
  `/devices/config` sync returned 204 (device not adopted — or a transient
  server-side condition such as a deploy or database pressure), the firmware
  called `stopCloudIOWatchdog()` and never retried the cloud connection again:
  the device stayed connected to the local broker (Home Assistant kept working)
  but disappeared from CloudIO until a manual power cycle or a WiFi drop.
  Affected mainly HAN/PZEM energy meters, whose frequent MQTT reconnects made
  them far more likely to hit a bad window. The watchdog now backs off for
  ~30 minutes after a 204 and then asks again, forever. A successful sync
  clears the backoff.
- **Firmware only built on case-insensitive filesystems.** `src/Sensors.cpp`
  included `<SensirionI2CSht4x.h>` while the library ships
  `SensirionI2cSht4x.h`, so every Linux build (including CI) failed. The SHT4x
  dependency is now pinned instead of tracking upstream HEAD.

### Build
- CI builds all four release environments and publishes them to the OTA folder.

## [9.17] - 2026-02-14

### Release
- Promoted stable release from `9.17-dev`.
- Includes CloudIO/webpanel/build-flow improvements from the 9.17 development cycle.
- Added `## [9.17]` release section to satisfy strict release validation checks.
- Verified all configured PlatformIO environments build successfully for the 9.17 release snapshot.

## [9.17-dev] - 2026-02-12

### Build and Versioning
- Added support for local overrides via `platformio_override.ini`.
- Added `${extra.wifi_flags}` injection so local Wi-Fi settings stay out of git.
- Switched version define to string format: `VERSION='"${extra.version}"'`.
- Updated firmware reporting to use `String(VERSION)` for API, mDNS, and Home Assistant metadata.
- Improved `tools/extra_script.py` parsing for quoted `VERSION` values.
- Kept `platformio_override.ini` ignored as a local-only file.
- Added `tools/validate_release.sh` for pre-release metadata validation (version, changelog, release envs, OTA/config URL checks).
- Added automatic pre-build hooks in `tools/extra_script.py`:
  - run `tools/html_converter.sh`
  - run `tools/validate_release.sh`
- Added skip toggles in `platformio.ini`:
  - `SKIP_HTML_CONVERT`
  - `SKIP_RELEASE_VALIDATE`
- Enforced `WEB_SECURE_ON` in production/non-debug profiles and removed debug defaults from release builds (`platformio.ini`).
- Automated webpanel asset cache token versioning during HTML conversion using project version (`[extra] version`), removing manual hardcoded `?v=` updates.

### Security
- Stopped logging credential values in debug output (`src/CoreWiFi.cpp`, `src/ConfigOnofre.cpp`).
- Switched state-changing API routes to `POST` (`/reboot`, `/load-defaults`, `/templates/change`) and updated webpanel calls; temporary `GET` compatibility remains for older clients.
- Migrated CloudIO config and OTA endpoints from `http://` to `https://` in firmware constants (`include/Constants.h`).

### CloudIO
- Normalized firmware version in cloud config payload (strip `-dev` suffix for backend compatibility).
- Updated CloudIO config request to use secure client for HTTPS and added one-time silent HTTP fallback on connection/TLS failure to prevent restart loops (`src/CloudIO.cpp`).
- Kept serial logs clean by removing fallback/URL noise while preserving request status output (`src/CloudIO.cpp`).
- Validated OTA update flow over HTTPS on ESP8266 (`Update Success`) with successful reconnect to CloudIO/MQTT after reboot.

### Webpanel
- Replaced `parseFloat` version compare with robust parser/comparator for `-dev` formats.
- Removed hardcoded API base URL and switched to same-origin requests.

### Code Quality
- Replaced deprecated ArduinoJson `containsKey()` checks with `isNull()` guards in config update flow.
- Added explicit ESP8266 no-op switch cases for ESP32-only drivers (`TMF882X`, `LD2410`) to clear switch warnings.

### Process and Release
- Added `docs/RELEASE_WORKFLOW.md` with CP/PR workflow steps.
- Added branch naming convention for CP branches.
- Added release checklist in repo docs.
- Added `tools/generate_release_notes.sh` to create `RELEASE_NOTES_DRAFT.md` from git history.

## Baseline - before 9.17-dev

- Snapshot before the `9.17-dev` maintenance and build-flow updates. Labelled
  `9.163` at the time, renamed here so it cannot be mistaken for the released
  9.163 above.
