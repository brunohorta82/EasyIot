<p align="center">
  <img src="screenshots/logo.png" width="200" alt="OnOfre">
</p>

<h1 align="center">EasyIot</h1>

<p align="center">
  Firmware aberto para automação domiciliária em ESP8266 e ESP32.<br>
  Corre sozinho, sem nuvem obrigatória, e integra-se no Home Assistant por descoberta automática.
</p>

<p align="center">
  <img alt="versão" src="https://img.shields.io/badge/firmware-9.311-97D700">
  <img alt="alvos" src="https://img.shields.io/badge/alvos-ESP8266%20%C2%B7%20ESP32%20%C2%B7%20C3%20%C2%B7%20C6%20%C2%B7%20S3-blue">
  <a href="https://www.paypal.me/bhonofre"><img alt="donativo" src="https://img.shields.io/badge/donativo-PayPal-green"></a>
</p>

---

O EasyIot é o firmware oficial das placas **OnOfre** e funciona em qualquer placa
baseada em ESP8266 ou ESP32. Configura-se por um painel web servido pelo próprio
equipamento — sem aplicação para instalar, sem conta para criar, sem ligação à
Internet para funcionar.

Tudo o que o equipamento faz, decide-o ele: as luzes respondem ao botão de parede
mesmo com o Wi-Fi em baixo, e um programa de rega continua a correr se a rede
falhar a meio.

<p align="center">
  <img src="screenshots/panel-overview.png" width="100%" alt="Painel de controlo do EasyIot">
</p>

<p align="center"><sub>O ecrã «Inversor» de uma ponte Deye. A captura da rega, mais abaixo, ainda é do painel anterior à versão 9.272.</sub></p>

## O que faz

### Comandar

| | |
|---|---|
| **Luzes e tomadas** | botão de pressão ou interruptor, com desligar automático opcional |
| **Estores** | um botão, dois botões ou dois interruptores, com tempos de subida e descida |
| **Portões** | impulso com tempo configurável, com sensor de fim de curso opcional; motor DC com ponte BTS7960 na imagem Onofre Motor ([docs](docs/ONOFRE_MOTOR.md)) |
| **Rega** | electroválvulas com contagem decrescente por zona |
| **Fita LED** | fitas endereçáveis dos mesmos tipos que o WLED (WS2812, WS2813, WS2815 e as de relógio), com efeitos, paletas, segunda e terceira cor e oito predefinições; efeitos que reagem à música na BTF SP803E (só ESP32) |
| **Ar condicionado** | **Samsung** pelos bornes F1/F2, nas duas gerações do protocolo (NASA e a anterior): ligar, modo, temperatura, ventoinha e oscilação, uma entrada por unidade interior ([docs](docs/SAMSUNG_NASA_BUS.md)). Aparelhos com placa **Midea** (Junkers, Bosch Climate) pela ficha do módulo Wi-Fi ([docs](docs/MIDEA_UART.md)) |
| **Aquecimento** | caldeira e termóstato de sala ligados por ESP-NOW, com modos (desligado, manual, horário, ausente, anti-gelo) e horário semanal ([docs](docs/ONOFRE_CALDEIRA.md)) |
| **Presença liga saídas** | um sensor de presença pode ligar saídas do próprio equipamento e desligá-las ao fim de um tempo, sem passar pela rede |

### Medir

| | |
|---|---|
| **Temperatura e humidade** | DHT11, DHT21, DHT22, DS18B20, SHT4X |
| **Energia** | PZEM-004T v1 e v3, contador da rede por **HAN / Modbus**, e inversor híbrido **Deye** (monofásico e trifásico, com a porta GEN) lido pela rede através do logger Solarman (só ESP32) ou por Bluetooth através do logger WiBLE (ESP32 de 8 MB) |
| **Água** | contador de água por indução com o **LDC1612**, lido através do registo do próprio contador, com calibração guiada no painel |
| **Presença e movimento** | PIR e radares **LD2410** / **LD2420** / **LD2412**, com a afinação dos LD2410 e LD2412 no painel |
| **Distância e nível** | HC-SR04, TMF882X, laser **TOFSense** e radar de nível **SEN0676** (até 40 m). Os dois últimos, nas imagens ESP32, mostram a distância ou o nível de um tanque em percentagem |
| **Estado** | porta, janela, chuva |
| **Luminosidade** | LTR303, em lux |
| **Ar condicionado** | temperatura de cada divisão e consumo do conjunto, lidos do próprio aparelho |

### Rega autónoma

Programas com hora de início, dias da semana e duração por zona. O ciclo corre
no equipamento, não na nuvem nem no Home Assistant. Salta o ciclo se o sensor de
chuva estiver activo, e limita quantos sectores abrem ao mesmo tempo — porque a
pressão da água é que decide, não o software.

<p align="center">
  <img src="screenshots/panel-irrigation.png" width="100%" alt="Rega com programas e contagem decrescente por zona">
</p>

### Integrar

| | |
|---|---|
| **MQTT** | broker local, tópicos por função |
| **Home Assistant** | descoberta automática; sensores de energia e água entram nos painéis de Energia e Água, e cada unidade de ar condicionado é uma entidade de clima |
| **KNX** | endereço de grupo por actuador |
| **OnOfre Cloud** | opcional, para acesso remoto, apps OnOfre e actualizações |
| **REST + SSE** | `/config`, `/features`, `/irrigation`, `/api/pins`, `/logs` e um fluxo de eventos ao vivo em `/events` |

## O painel

Servido pelo equipamento, sem dependências externas — funciona numa cave sem Internet.

**Seis ecrãs em todas as imagens:** Início, Funções, Pinos, Wi-Fi, MQTT e Sistema.
No computador ficam numa barra lateral; no telefone, numa barra em baixo, e o que
não couber vai para «Mais».

**Um ecrã próprio por tipo de equipamento.** As imagens feitas para uma tarefa
abrem no ecrã dela: Ar condicionado, Inversor, Fita LED, Caldeira, Clima, Rega ou
Motor. O Início continua no menu, ao lado, com a rede, o sinal Wi-Fi, o tempo
ligado e os acessórios que o ecrã próprio não mostra. Cada ecrã só é carregado
quando se abre e só vem nas imagens que o usam.

<p align="center">
  <img src="screenshots/panel-ac.png" width="100%" alt="Ecrã Ar condicionado, com três unidades interiores">
</p>

<p align="center">
  <img src="screenshots/panel-inicio.png" width="72%" alt="Início: rede, sinal Wi-Fi, memória e sensores">
  <img src="screenshots/panel-phone.png" width="22%" alt="O painel num telefone">
</p>

**Mapa de pinos lido da própria placa.** Mostra a que função pertence cada pino
ocupado e quais estão reservados. A lista vem do firmware, não da página, por isso
não mente sobre o que aquela placa aceita.

<p align="center">
  <img src="screenshots/panel-pinout.png" width="100%" alt="Mapa de pinos">
</p>

**Predefinições** para as montagens comuns — duas luzes, duas tomadas, estore,
portão, contador HAN, rega, contador de água e, nas imagens que os trazem,
aquecimento central, termóstato e fita LED — e configuração função a função
quando é preciso sair delas.

<p align="center">
  <img src="screenshots/panel-features.png" width="100%" alt="Configuração de funções">
</p>

**Diagnóstico** com memória, tempo ligado, estado da rede e das ligações, o
motivo do último reinício, e o registo do próprio equipamento — o que ele viu
desde que arrancou, que é o que interessa colar num relato de avaria.

**MQTT sem adivinhar o endereço:** «Procurar servidores» encontra os brokers
que existem na rede do equipamento.

<p align="center">
  <img src="screenshots/panel-diagnostics.png" width="100%" alt="Diagnóstico">
</p>

**Tema claro e escuro**, e o painel adapta-se ao telefone.

<p align="center">
  <img src="screenshots/panel-overview-light.png" width="100%" alt="Painel em tema claro">
</p>

## Instalar

As placas OnOfre já vêm com o firmware instalado e actualizam-se pelo ar. Numa
placa própria, grava uma das imagens publicadas por USB, a partir do browser, com
o [instalador](https://cloudio.bhonofre.pt/flash/), ou compila e grava — ver
[Compilar](#compilar).

1. **Ligar ao ponto de acesso** que a placa cria, `OnOfre-16776767-9x311` por
   exemplo, com a palavra-passe `bhonofre`.
2. **Abrir `http://192.168.4.1`**, escolher a rede Wi-Fi, dar um nome ao
   equipamento e, se quiseres, uma predefinição de funções.
3. **Abrir o painel** em `http://<nome>.local` ou pelo endereço IP.
4. **Configurar as funções** — que pinos, que tipo, que tempos.
5. **Opcional:** apontar o MQTT ao broker do Home Assistant. As entidades
   aparecem sozinhas, sem YAML.

<p align="center">
  <img src="screenshots/panel-network.png" width="100%" alt="Configuração de rede e MQTT">
</p>

### Valores por omissão

| | |
|---|---|
| Palavra-passe do ponto de acesso | `bhonofre` |
| Painel web | sem palavra-passe |

Como num Shelly, o painel web e a API HTTP não pedem palavra-passe por omissão. Para os proteger, liga **Proteger o painel com palavra-passe** em **Sistema → Acesso ao painel** e escolhe o utilizador e a palavra-passe. Sem ela, quem está na tua rede Wi-Fi pode mudar a configuração do equipamento ou instalar firmware, por isso liga-a se a rede não for só tua. A palavra-passe do ponto de acesso não se muda no painel.

Equipamentos que vêm de uma versão anterior à 9.275: os que ainda tinham a palavra-passe de fábrica (`admin` / `xpto`) ficam sem palavra-passe; os que tinham uma palavra-passe escolhida continuam protegidos com ela. A API não devolve palavras-passe: `GET /config` diz só se a proteção está ligada (`apiAuth`), e as palavras-passe do Wi-Fi, do MQTT e da CloudIO nunca saem do equipamento.

## Hardware

Compila para **ESP8266**, **ESP32**, **ESP32-C3**, **ESP32-C6** e **ESP32-S3**. As
placas OnOfre trazem o firmware instalado.

<p align="center">
  <img src="screenshots/v6.png" width="45%" alt="OnOfre V6">
  <img src="screenshots/prog-usbc.png" width="45%" alt="Programador OnOfre">
</p>

* [Placa OnOfre](https://github.com/brunohorta82/BH_OnOfre)
* [Placa PZEM](https://github.com/brunohorta82/BH_PZEM_ESP8266)

### Imagens publicadas

Cada versão publica uma imagem por tipo de placa, e cada placa só recebe
actualizações da sua. O nome é o que o painel mostra depois de gravada. A lista é
a da matriz de publicação em
[firmware-ota.yml](.github/workflows/firmware-ota.yml).

| Chip | Imagem | Para quê |
|---|---|---|
| ESP8266 (4 MB) | OnOfre | luzes, tomadas, estores e portões |
| | OnOfre Han | contador da rede pela porta HAN |
| | OnOfre PZEM | medição de energia com PZEM-004T |
| ESP32 | OnOfre 32 (8 MB) e OnOfre 32 (4 MB) | imagem geral |
| | OnOfre SP803E LED | controlador de fita BTF SP803E, com microfone |
| | Onofre Motor | motor DC de portão numa ponte BTS7960 |
| | OnOfre Climate | caldeira e termóstato de sala |
| | OnOfre Climate PICO e OnOfre PZEM PICO | as mesmas funções num ESP32-PICO com 8 MB |
| | OnOfre AC | ar condicionado Samsung, num M5Stack ATOM Lite com ATOM Tail485 |
| ESP32-S3 (8 MB) | OnOfre AC | o mesmo num M5Stack AtomS3 Lite; também fala com aparelhos de placa Midea |
| ESP32-C3 (4 MB) | OnOfre LED | fita LED |
| | OnOfre C3 | as funções do OnOfre num XIAO ESP32-C3 |
| | OnOfre Han | contador da rede pela porta HAN |
| ESP32-C6 | OnOfre C6 | imagem geral |
| | OnOfre Garden | rega |
| | OnOfre Han e Nikito Easy HAN | contador da rede; a segunda é para a placa EasyHAN B5 |
| | OnOfre Bridge | ponte do inversor Deye por Bluetooth; também lê o barramento Samsung F1/F2 |
| | OnOfre Climate | caldeira e termóstato de sala |
| | OnOfre LED | fita LED |
| | OnOfre Water e OnOfre Mini Water | contador de água, a primeira na M5Stack Unit C6L com ecrã |

Em preparação para a 9.312: **OnOfre AC Midea**, para um ESP32-C3 SuperMini
ligado à ficha do módulo Wi-Fi de um aparelho com placa Midea.

## Compilar

Visual Studio Code com PlatformIO.

```bash
pio run -e ESP8266_RELEASE          # ou ESP32_RELEASE, ESP32C3_HAN, ESP32C6_...
pio run -e ESP8266_RELEASE -t upload --upload-port /dev/cu.usbmodemXXXX
```

Antes de um commit ou pull request:

```bash
python3 tools/check_project.py --quick
python3 tools/check_project.py --build ESP8266_DEBUG    # com compilação
```

A matriz completa das verificações está em
[docs/RELEASE_WORKFLOW.md](docs/RELEASE_WORKFLOW.md#project-checks).

Para ver actualizações de dependências sem mexer no `platformio.ini`:

```bash
python3 tools/audit_dependencies.py
python3 tools/audit_dependencies.py --env ESP8266_DEBUG
```

### Binários locais

Depois de compilar, `tools/export_firmware.py` guarda o binário como candidato,
verifica-o por SHA-256 e, depois de testado na placa, promove-o a versão conhecida
e funcional. Os ambientes com `DEBUG` ou `RELEASE` no nome guardam o candidato
automaticamente no fim de uma compilação bem sucedida. A pasta `firmware_bins/`
é local e está fora do Git.

Comandos de publicação e promoção em
[docs/RELEASE_WORKFLOW.md](docs/RELEASE_WORKFLOW.md#local-firmware-binaries).

## Mais

* [bhonofre.pt](https://bhonofre.pt) — painel CloudIO, para gerir os equipamentos à distância
* [Tutoriais em vídeo](https://www.youtube.com/watch?v=OZenBfHWtak&list=PLxDLawCWayzDqAgOpIDJ-DHFAXYd_S-pr)

## Donativos

Se o projecto te foi útil:

[![Donativo](https://img.shields.io/badge/Donate-PayPal-green.svg)](https://www.paypal.me/bhonofre)

---

<p align="center">
  Feito em Portugal · código aberto
</p>
