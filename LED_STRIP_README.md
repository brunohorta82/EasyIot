# Fita LED (estilo WLED) para o EasyIot

Módulo opcional: só entra no firmware com `-D LED_STRIP`. Sem essa flag o código fica igual ao original.

## Como se usa
O módulo vem incluído nos firmwares ESP32 e ESP32-C3 e só liga quando crias a função. A Rega C6 (`ESP32C6_IRRIGATION`) deixou de o trazer: os controladores de rega não têm fita e precisam do espaço. Os ESP8266 não o trazem (não têm memória para ele) e o painel nem o oferece.

1. Grava um ambiente ESP32 (placas de 4 MB, como o ESP32-PICO: `ESP32_4M_DEBUG` ou `ESP32_4M_RELEASE`;
   placas de 8 MB: `ESP32_DEBUG` ou `ESP32_RELEASE`; ESP32-C3: `ESP32C3_LED_DEBUG` ou `ESP32C3_LED_RELEASE`; controlador BTF SP803E: `ESP32_SP803E_RELEASE`, ver abaixo; o `ESP32C3_HAN` é para o contador de energia e
   configura o Wi-Fi por Bluetooth, sem access point).
2. No painel, em **Funções → Nova função**, escolhe o tipo **Fita LED**, dá-lhe um nome, escolhe o **GPIO**
   de dados e o **número de LEDs**, e carrega em **Adicionar função**.
3. A fita aparece na **Visão geral**, em Acessórios, como um mosaico: clicar liga e desliga. A **rodinha** do mosaico
   abre uma janela com cor, brilho, efeito, velocidade, intensidade e número de LEDs.
4. Na lista de funções ficam o endereço KNX e o botão **Remover função**. Para mudar o pino, remove a função e cria-a de novo.

Na lista de funções há o campo **Endereço KNX** (área / linha / membro), como nas luzes: liga/desliga a fita e devolve o estado ao bus.

**Segmentos:** na janela da rodinha podes dividir a fita em até 8 zonas (**+ Dividir**), com o LED inicial e final de
cada uma. Escolhe o segmento no seletor e define a cor, o brilho, o efeito, a velocidade e a intensidade só dessa zona, ou
"Todos os segmentos" para mexer em tudo. O botão do mosaico liga e desliga a fita toda; cada segmento tem também o seu
interruptor. Pelo MQTT, usa `"seg": n` num comando para o dirigir a um segmento, e
`"segments": [{"start":0,"stop":29},{"start":30,"stop":59}]` para definir as zonas. O Home Assistant e o KNX
controlam a fita toda.

Só pode existir uma fita. O GPIO escolhido fica reservado: nenhuma outra função o pode usar.
Evita 6 a 11, 16 e 17 (flash interna nos módulos PICO), 0, 2, 12, 15 (arranque) e 21/22 (I2C do firmware).

## BTF-Lighting SP803E (WLED-ESP32)
O ambiente `ESP32_SP803E_RELEASE` (variante OTA `ESP32-SP803E`) é para o controlador **BTF-Lighting SP803E**:
ESP32-WROOM-32 de 4 MB, saída de dados da fita no **GPIO16** e tecla da própria placa no **GPIO0**. Os pinos já vêm no
firmware (`-D LED_STRIP_PIN=16`, `-D LED_STRIP_BUTTON_PIN=0`).

- **Fita:** no painel, em Nova função → **Fita LED**, o GPIO16 aparece à cabeça da lista (só para a fita) e vem escolhido.
  É o único pino que a fita aceita além dos da lista geral; relés, estores e sensores continuam sem o poder usar.
  Fitas de um fio, RGB ou RGBW, fitas com relógio e fitas analógicas por PWM (ver **Tipos de fita**). Para uma fita
  analógica, os **GPIO25, 26 e 27** (as saídas PWM da placa) vêm escolhidos como canais. Ainda não há microfone (GPIO36).
- **Tecla (GPIO0):** toque curto liga/desliga a fita; carregar cerca de 1 s e largar passa ao preset seguinte (ou, sem
  presets guardados, à cor seguinte); carregar **10 s** e largar (antes dos 30 s) repõe o dispositivo de fábrica, o mesmo que o botão do painel
  (apaga a configuração e reinicia, também sem fita criada). A reposição só acontece ao largar: carregar mais de 30 s não
  faz nada, para que uma linha presa em baixo (por exemplo um terminal série que só ativa o DTR) nunca apague a placa.
  O pino só é lido, nunca é saída. Uma tecla que ainda esteja carregada quando o firmware arranca é ignorada até a largares.
- **Alimentação:** 5 a 24 V DC, igual à da fita (5 V, 12 V ou 24 V).

### Gravar por USB-C (a primeira vez)
A placa vem com WLED. A porta **USB-C** tem circuito de auto-download: não é preciso ligar o GPIO0 à mão. Usa um cabo de
dados (um cabo só de carga não aparece como porta série).

1. **Guarda primeiro uma cópia do WLED original** (4 MB inteiros), para poderes voltar atrás:
   `esptool.py --port <porta> --baud 460800 read_flash 0 0x400000 sp803e-wled-original.bin`
   (no macOS a porta é `/dev/cu.usbserial-*` ou `/dev/cu.wchusbserial*`; no Linux `/dev/ttyUSB0`). Para repor:
   `esptool.py --port <porta> --baud 460800 write_flash 0 sp803e-wled-original.bin`.
2. **Apaga a flash e grava:** a tabela de partições é outra, por isso a primeira gravação tem de apagar tudo:
   `pio run -e ESP32_SP803E_RELEASE -t erase` e depois `pio run -e ESP32_SP803E_RELEASE -t upload`.
   O `erase` apaga também as definições do WLED (Wi-Fi incluído).
3. A placa arranca em modo de configuração (access point) como as outras ESP32 e só pede Wi-Fi e nome: a fita já vem
   criada no GPIO16 como WS2812B com 60 LEDs, ordem GRB (`-D LED_STRIP_MODE`, predefinição «Fita LED»). Ao abrir o painel
   pela primeira vez aparece **Configura a tua fita** (tipo, número de LEDs, ordem das cores, limite de corrente);
   **Usar predefinição** deixa a fita como está. Fitas com relógio ou PWM configuram-se depois na roda dentada da fita.
4. As atualizações seguintes fazem-se por web ou pela nuvem, **dentro do mesmo ambiente** (a variante `ESP32-SP803E`
   só recebe imagens para esta placa); só se volta a apagar para mudar de ambiente.

## Atualizar e nuvem
- **Atualizar por web (a que funciona com este firmware):** no painel, em Sistema → **Atualizar por ficheiro**, envia o
  `firmware.bin` que o PlatformIO gera em `.pio/build/<ambiente>/firmware.bin`. A fita e as definições mantêm-se.
  Não uses o botão **Procurar atualização**: descarrega o firmware oficial, sem a fita LED.
- Só se atualiza por web **dentro do mesmo ambiente** (a tabela de partições tem de ser a mesma). Para mudar de ambiente
  grava por USB com `-t erase`. Se o ficheiro for maior do que a ranhura (1,75 MB nos ambientes `4M` e no C3), a
  atualização falha: confirma a percentagem de `Flash:` no fim da compilação.
- **Nuvem (CloudIO):** o dispositivo liga-se ao servidor, mas responde "not adopted" até o equipamento ser associado a uma
  conta no painel CloudIO (bhonofre.pt). Isso faz-se no serviço da OnOfre, e não no firmware.
  Depois de adotado, a fita vai para a nuvem como uma função da família **LIGHT** com o driver **LED_STRIP**, que o
  CloudIO trata como luz de cor: comandos em `<utilizador>/<chipId>/light/led/set` e estado retido em `.../light/led/status`,
  com o mesmo JSON do MQTT local.

## Transições e limite de corrente
- **Transição (ms):** ligar, desligar, mudar de cor, de brilho e ligar/desligar segmentos faz-se com um desvanecimento suave
  (400 ms por omissão; 0 = sem transição).
- **Limite da fonte (A):** diz quanto a tua fonte aguenta (por exemplo 2 A) e o firmware reduz o brilho sempre que a luz
  pedida passaria disso. 0 = sem limite. O consumo é estimado a partir das cores acesas e de **Consumo de 1 LED a branco**
  (60 mA numa WS2812B; ajusta se a tua fita gastar outro valor). A janela mostra o consumo estimado e avisa quando está a
  reduzir. É uma estimativa: deixa uma margem para a fonte, e não substitui um fusível.
- Por MQTT: `"transition": 400`, `"limit": 2000` (mA) e `"maPerLed": 60`.

## Tipos de fita
Os mesmos tipos de um fio que o WLED, com a biblioteca NeoPixelBus (a do WLED). Na janela da rodinha, em
**Ajuste de cores**, escolhe o **Tipo de fita** (vem escrito na fita ou na caixa):

| Tipo | Canais | Notas |
|---|---|---|
| WS2812B / WS2813 / WS2815 (800 kHz) | RGB | o tipo de sempre; WS2811 a 800 kHz também é este |
| WS2811 (400 kHz) | RGB | WS2811 no modo lento |
| SK6812 RGB | RGB | |
| GS8208 | RGB | |
| TM1914 | RGB | sinal invertido; usa só a entrada DIN |
| SK6812 RGBW | RGBW | |
| WS2814 RGBW / RGBWW | RGBW | |
| TM1814 RGBW | RGBW | sinal invertido; corrente de 22,5 mA por canal, como no WLED |
| UCS8904 RGBW | RGBW | 16 bits por canal |
| APA102 / SK9822 | RGB | dados + relógio; costuma ser BGR |
| WS2801 | RGB | dados + relógio; costuma ser RGB |
| LPD8806 | RGB | dados + relógio; 7 bits por canal |
| LPD6803 | RGB | dados + relógio; 5 bits por canal |
| P9813 | RGB | dados + relógio; costuma ser BGR |
| PWM 1 canal | branco ou uma cor | um pino |
| PWM 2 canais | branco quente + frio (CCT) | um pino por canal: quente, frio |
| PWM 3 canais | RGB | R, G, B |
| PWM 4 canais | RGBW | R, G, B, W |
| PWM 5 canais | RGB + quente + frio | R, G, B, quente, frio |

Ao escolher o tipo aparecem os pinos que ele precisa: **dados**, **dados + relógio**, ou um pino por canal PWM. Nada muda
até carregares em **Aplicar tipo e pinos**: o firmware confirma primeiro que os pinos são saídas válidas, que nenhuma
outra função os usa e que nenhum se repete (o relógio tem de ser diferente dos dados). Se algo falhar, a fita fica como
estava e a janela diz porquê. Ao mudar para um tipo com relógio, a ordem das cores passa à habitual desse chip.

**Fitas com relógio:** saem pelo periférico SPI, em quaisquer dois pinos. A **velocidade do relógio** tem os cinco
degraus do WLED: 1, 2, 5, 10 e 20 MHz (1 MHz por omissão). Se a fita tremer ou falhar no fim, baixa a velocidade.

**Fitas PWM (analógicas):** uma saída LEDC por canal. A **frequência PWM** tem os cinco degraus do WLED à volta da
base dele (19 531 Hz no ESP32; 9 765 Hz no C3): metade, 2/3, a base (por omissão), o dobro e 10/3. A resolução
é de 12 bits nas frequências baixas e desce nas altas. A correção gama aplica-se com a resolução toda. Como no WLED, a
fita inteira é **um só píxel**: os efeitos que precisam de LEDs individuais (arco-íris, perseguição...) passam a mudar a
cor da fita toda. O número de LEDs fica guardado para quando voltares a uma fita digital. A ordem das cores não se usa
(a ordem é a dos pinos) e o limite de corrente também não. Nas fitas de 1 e 2 canais, o nível vem do canal mais forte
da cor, por isso os efeitos continuam a piscar e a respirar.

**Temperatura de cor (CCT, PWM de 2 e 5 canais):** guarda-se e publica-se em **Kelvin**, entre 2700 K (só quente) e
6500 K (só frio), com o slider **Temperatura de cor**. Escolhemos Kelvin por ser o que o Home Assistant usa
(`color_temp_kelvin`) e o que se lê nas caixas das fitas. Por MQTT aceita-se `"cct"` como no WLED (0-255 relativo, ou
Kelvin a partir de 1000) e `"color_temp"` como no Home Assistant (Kelvin, ou mireds abaixo de 1000).

Uma fita configurada antes desta versão continua como WS2812B, com a ordem de cores que tinha.

**Canal branco (só RGBW)**, como o «auto white» do WLED: *Nenhum* (só o branco manual), *Mais brilho* (branco =
o menor dos três canais, a cor fica igual), *Preciso* (o mesmo branco, tirado à cor), *Duplo* (o branco manual quando
está acima de 0, senão como *Mais brilho*) e *Máximo* (branco = o maior dos três canais). O slider **Branco** só
aparece onde atua, em *Nenhum* e *Duplo*; nos outros modos o branco vem da cor.

Por MQTT: `"stripType": 0..18` (ou o nome, p. ex. `"SK6812_RGBW"`, `"APA102"`, `"PWM_RGBWW"`), `"whiteMode": 0..4` (ou `"accurate"`),
`"white": 0..255`, e o Home Assistant pode mandar `"color": {"r":..,"g":..,"b":..,"w":..}` (RGBW) ou
`{"r":..,"g":..,"b":..,"c":..,"w":..}` (RGBWW: branco frio e quente). Pinos e velocidade vão com o tipo:
`{"stripType": "APA102", "pins": [16, 18], "busSpeed": 2}` (dados, relógio) ou
`{"stripType": "PWM_RGB", "pins": [25, 26, 27]}`; `busSpeed` é o degrau 0..4. O estado das fitas RGBW leva `"white"`
e `color.w`, com `"color_mode": "rgbw"`; o das fitas RGB fica igual ao que era. As PWM publicam `"color_mode"`
`"brightness"` (1 canal), `"color_temp"` (2 canais, com `"color_temp"` em Kelvin), `"rgb"`, `"rgbw"` ou `"rgbww"`
(com `color.c`, `color.w` e `"color_temp"`); a descoberta do Home Assistant anuncia o mesmo modo e volta a ser enviada
quando o modo muda. O `/ledstate` diz `"pins"`, `"busSpeed"`, `"cct"` e, se o último pedido foi recusado, `"hwError"`
(2 pino inválido, 5 ocupado, 8 faltam pinos, 9 pino repetido).

## Ajuste de cores
Na janela da rodinha, em **Ajuste de cores**:
- **Ordem das cores:** se o vermelho sair verde ou azul, escolhe outra (GRB é o normal nas WS2812B). Aplica-se logo, sem reiniciar.
- **Correção gama (2,2 ou 2,8):** os LEDs são lineares e o olho não, por isso as cores fracas parecem lavadas e um vermelho
  com um pouco de verde ou azul fica rosa. Com a gama, as cores ficam mais fiéis e as transições mais naturais.
- **Vermelho, verde e azul (%):** balanço de brancos. Baixa o verde e o azul se o vermelho sair rosado, ou o canal que
  domina se o branco sair com cor. O consumo estimado e o limite de corrente já contam com estes ajustes.
- Por MQTT: `"colorOrder": 0..5` (GRB, RGB, BRG, RBG, GBR, BGR; ou o nome, p. ex. `"BRG"`), `"gamma": 10|22|28` e
  `"cal": [100, 90, 80]`.

## Efeitos (31)
Fixo, Piscar, Respirar, Arco-íris, Varrimento, Perseguição, Scanner, Cintilar, Fogo, Meteoro, Estroboscópio,
Ciclo de cor, Teatro arco-íris, Luzes em movimento, Faíscas, Plasma, Confetti, Relâmpago, Vela, Polícia,
Batimento, Malabarismo, Gradiente, Nuvens, Sinelon, Bolas Saltitantes, Fogo de Artifício, Pacifica, Ondas de Cor,
TwinkleFox e TwinkleCat. Os efeitos novos estão no fim da lista, por isso o que já tinhas
guardado mantém-se. A **velocidade** e a **intensidade** mexem em cada efeito à sua maneira (por exemplo, no
Relâmpago a intensidade é a frequência dos clarões). O Fogo, a Polícia e o Arco-íris usam as suas próprias cores.
Para acrescentar mais, edita `include/LedEffects.h` (o motor, que se testa no PC com `tools/test_led_effects.cpp`) e a
lista `LED_EFFECTS` em `webpanel/js/index.js`.

## Efeitos sonoros (só no SP803E)
O `ESP32_SP803E_RELEASE` tem mais cinco efeitos, no fim da lista (ids 31 a 35), que reagem ao microfone da placa:
**VU Bar** (barra de volume com marcador de pico), **Beat Pulse** (a fita pisca a cada batida e a cor avança na
palete), **Spectrum** (graves, médios e agudos em três barras), **Sound Sparkle** (faíscas que aumentam com o som) e
**Sound Wave** (onda que anda e brilha com o volume). Usam a palete, a cor 2 (fundo) e a cor 3 (realce) como os outros;
sem som (ou sem microfone) ficam todos numa respiração suave. Nas outras placas estes efeitos não existem.
- O microfone é analógico, no **GPIO36** (ADC1, constante `SP803E_MIC_PIN` em `include/AudioInput.h`), lido pelo
  I2S em modo ADC com DMA: não gasta tempo de CPU nem usa o ADC2 (do Wi-Fi). Só está a amostrar enquanto a fita
  está ligada e algum segmento usa um efeito sonoro; 10 s depois de deixar de ser preciso, pára.
- **Sensibilidade** (0 a 255, 128 = neutra) e **interruptor do microfone**, no painel (roda dentada da fita), gravados
  com a fita (`mg` e `mi` em `/led.json`; ficheiros antigos carregam ligado e neutro). Por MQTT/nuvem: `"mic": true|false`
  e `"micGain": 0..255` no comando e no estado; no Home Assistant aparece o slider **sensibilidade do microfone**.
- Para confirmar o microfone: o painel mostra, com um efeito sonoro ativo, a taxa de amostragem, a base (DC, perto de
  1400 a 2000), o ruído e o sinal em contagens do ADC. Sala calada: sinal baixo e estável; uma palma: sobe várias vezes.
- A matemática (volume com ganho automático, ruído de fundo, graves/médios/agudos por Goertzel, batidas) está em
  `include/AudioReactive.h` e testa-se no PC: `python3 tools/test_audio_reactive.py`.

## Página web
Abre `http://<nome>.local/led` (mesmo utilizador e palavra-passe do painel). Tem ligar/desligar, cor, brilho,
efeito, velocidade, intensidade e número de LEDs, e funciona bem no telemóvel.
API: `GET /led/state` e `POST /led/set` (o mesmo JSON do MQTT).

## Home Assistant
Aparecem sozinhos: uma luz **Fita LED** (cor, brilho, efeito; numa fita RGBW, em modo `rgbw`, com o branco) e dois
sliders, **Velocidade** e **Intensidade**.
Os 31 efeitos aparecem na lista de efeitos da luz, com os nomes em inglês (Static, Blink, Breathe, …, TwinkleFox, TwinkleCat).
Para a Alexa, a integração é pela nuvem: depois de adotada, a fita aparece como luz com ligar/desligar,
brilho e cor. Efeitos e segmentos não têm vocabulário na Alexa e ficam no painel e no Home Assistant.

## MQTT
Comando em `onofre/<chipId>/led/set`, estado em `.../led/state`:

```json
{"state":"ON","brightness":180,"color":{"r":255,"g":0,"b":80},"effect":"Fire","speed":200,"intensity":120,"leds":90}
```
`ON` / `OFF` simples também funciona. O estado é gravado em `/led.json` (3 s depois da última alteração).

## Testar o motor de efeitos no PC
`g++ -std=c++11 -O1 -fsanitize=address,undefined test_effects.cpp -o t && ./t`
