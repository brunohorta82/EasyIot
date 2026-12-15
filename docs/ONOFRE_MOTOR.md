# Onofre Motor

Controlador de portão/porta com motor DC numa ponte BTS7960, como sabor do EasyIoT.
Parte do controlador «Portão DC (BTS7960)» que o **Nuno Barradas** escreveu sobre a 9.271.

- Env: `ESP32_MOTOR_RELEASE` (ESP32 clássico, 4 MB, partições do ESP32_4M, variante OTA `ESP32-MOTOR`).
- Flag: `ONOFRE_MOTOR`. Nenhum outro env a define; o ESP8266 e os outros ESP32 não levam código do motor
  (`tools/check_flavor_symbols.py`, `tools/test_motor_logic.py`).
- Na matriz de release (`firmware-ota.yml`): cada tag `v*` publica `ONOFRE_ESP32-MOTOR_RELEASE_<versão>.bin` em `FIRMWARE/ESP32-MOTOR/` (e o WEBFLASH). O equipamento pede `https://cloudio.bhonofre.pt/firmware/update/latest?variant=ESP32-MOTOR`; o CloudIO tem de conhecer a variante `ESP32-MOTOR`.

## Código

| Ficheiro | O quê |
|---|---|
| `include/MotorLogic.h` | Máquina de estados sem hardware (C++11): perfil de velocidade, inversões, anti-esmagamento, fotocélula, fecho automático, avarias. Testada no host. |
| `src/OnofreMotor.cpp` | Pinos, LEDC, ADC, debounce, `/motor.json`, MQTT, Home Assistant, API web. |
| `webpanel/js/flavor-motor.js` | Ecrã «Motor» do painel v2 (`#/f/motor`), servido em `/js/flavor-motor.js` só por este build. |
| `tools/test_motor_logic.cpp/.py` | Testes da máquina de estados e contratos de build/segurança. |

## Ligações por omissão (placa do Nuno)

| Função | GPIO | Notas |
|---|---|---|
| Enable (R_EN + L_EN) | 14 | Emite PWM no arranque do ESP32: precisa de pull-down na placa. |
| PWM abrir (R_PWM) | 0 | Pino de arranque: tem de estar em HIGH ao ligar. |
| PWM fechar (L_PWM) | 33 | |
| Fim de curso aberto | 18 | Opcional (aos pares). Sem fins de curso, o tempo diz quando chegou. |
| Fim de curso fechado | 19 | |
| Botoneira (passo a passo) | 17 | Opcional. |
| Fotocélula | 16 | Opcional; desligada por omissão. |
| Corrente a abrir (R_IS) | 32 | ADC1. Opcional (aos pares). Sem ela, não há anti-esmagamento. |
| Corrente a fechar (L_IS) | 34 | ADC1; sem pull-up interno. |

Os pinos mudam-se no ecrã Motor → Ligações e instalação (`POST /motor/pins`).

## Segurança (o que mudou em relação ao código original)

- Leitura de corrente no topo do ADC (≥ 3,1 V) a andar = **sobrecorrente**: pára e bloqueia. Antes era ignorada acima de 3,2 V.
- Leitura no topo com o motor parado durante 1 s = **sensor de corrente avariado**: o anti-esmagamento não funciona e o fecho automático fica parado.
- Anti-esmagamento: média de 160 ms (8 × 20 ms) e 100 ms acima do limite. Antes era uma média de 2 s (10 × 200 ms).
- Com fins de curso, passar o tempo previsto + 4 s sem chegar a um é **avaria** e a posição fica estimada. Antes assumia que tinha chegado.
- Os dois fins de curso ativos, ou o fim de curso oposto a fechar-se durante o movimento: pára (ligação ou sentido trocado).
- Fecho automático **desligado por omissão** e só com fotocélula, ou anti-esmagamento com sensor a funcionar. Nunca depois de uma avaria.
- Comandos MQTT nos 2 s após subscrever são ignorados: um `OPEN` retido no broker não abre o portão quando o equipamento volta a ligar.
- A API web (tarefa AsyncTCP) só põe comandos em fila; é o loop que mexe na ponte.
- Mudar pinos, sentido ou NA/NF pára o motor primeiro.
- O Enable desce antes de mexer no PWM. Os dois lados nunca recebem PWM ao mesmo tempo, e há sempre 500 ms com a ponte desligada antes de inverter.

## MQTT

Base: `onofre/<chipId>/motor`

| Tópico | Direção | Conteúdo |
|---|---|---|
| `state` | publica (retido) | JSON: `st` (open/closed/opening/closing/stopped), `pos`, `phase`, `phaseLabel`, `fault`, fins de curso, fotocélula, correntes, definições. |
| `set` | subscreve | `OPEN`, `CLOSE`, `STOP`, `PULSE` |
| `set_pos` | subscreve | 0–100 |
| `cfg/<chave>/set` | subscreve | `openS`, `closeS`, `autoCloseS`, `limitOpenV`, `limitCloseV` (número); `antiCrush`, `photocell`, `autoClose` (ON/OFF) |

O mesmo JSON do `state` vai por SSE (evento `motor`) para o painel.

## Home Assistant

Cover `gate` (abrir, fechar, parar, posição); botão «Passo a passo»; números (tempos, fecho automático, limites de corrente);
switches (anti-esmagamento, fotocélula, fecho automático); binários (fins de curso, fotocélula, avaria); sensores (estado do motor, correntes, última avaria).
O sentido do motor e o NA/NF dos contactos ficam só no painel: são opções de instalação.

## API web

| Rota | |
|---|---|
| `GET /motor/state` | estado + `cfg` (ou `created:false` e `defaultPins`) |
| `POST /motor/set` | `{cmd: open\|close\|stop\|pulse}` ou `{pos: 0..100}`, e/ou definições |
| `POST /motor/pins` | `{pins: {...}, invert, endstopsNC, photocellNC}` |
| `POST /motor/create` | cria o motor (pinos por omissão ou os enviados) |
| `POST /motor/remove` | remove o motor e as entidades do HA |

Também existe a predefinição «Onofre Motor» (Template 12).
