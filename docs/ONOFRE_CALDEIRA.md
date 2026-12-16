# Onofre Caldeira / Termóstato (`ESP32_BOILER_RELEASE`)

Imagem própria para a **caldeira** e o **termóstato de sala** (ESP-NOW) numa ESP32-WROOM-32 com 4 MB.
Variante OTA **`ESP32-BOILER`**. A matriz de release (`firmware-ota.yml`) publica-a como
`ONOFRE_ESP32-BOILER_RELEASE_<versão>.bin`.

## Porquê uma imagem própria

Os ecrãs «Caldeira» e «Clima» do painel v2 (`/js/flavor-heat.js`, cerca de 15 KB) já não cabem na imagem
genérica de 4 MB (`ESP32_4M_RELEASE`) com a margem de 32 KiB que o slot OTA exige. Por isso:

| Imagem | Lógica da caldeira / termóstato | Ecrãs Caldeira / Clima |
|---|---|---|
| `ESP32_BOILER_RELEASE` (`ESP32-BOILER`) | sim | sim |
| `ESP32_4M_RELEASE` (`ESP32-4M`) | sim (não parte depois de uma atualização) | não: aparecem no Início genérico |
| `ESP32_RELEASE` (8 MB) | sim | sim |

Na imagem de 4 MB, o `/config` não anuncia `boiler` nem `thermostat` em `flavorUi`. O painel mostra então o
Início genérico, e a API da caldeira (`/boilerstate`, `/boiler/set`, `/schedule`…) continua a responder.

## O que a imagem leva

- Leva: relés, KNX, sensores DS18B20/DHT (as sondas da caldeira), SHT4x (o termóstato), caldeira, termóstato e o
  horário semanal (#255). O nome no painel é **OnOfre Climate**.
- Fica de fora: energia (PZEM, OLED e o leitor Deye, por IP ou por Bluetooth), válvulas de rega, fita LED,
  radares (LD24xx), sensores de tempo de voo (TMF882x, TOFSense), contador de água e o agendador de rega.
- A mesma imagem existe no C6 de 16 MB (`ESP32C6_CLIMATE_RELEASE`, variante `ESP32-C6-CLIMATE`, nome OnOfre Climate).
  Não partilha atualizações com a ESP32.
- `tools/check_flavor_symbols.py` confirma isto no ELF de cada build.

O inversor Deye não se lê nesta imagem. Uma casa com Deye usa a OnOfre Bridge.

## Passar uma placa de 4 MB que já tem caldeira para `ESP32-BOILER`

As duas imagens usam a mesma tabela de partições (`partitions_custom_4m.csv`) e o mesmo LittleFS, por isso **a
configuração mantém-se** (Wi-Fi, MQTT, caldeira, emparelhamento ESP-NOW, horário).

1. **Pelo painel (sem cabo):** Sistema › Atualizar por ficheiro, escolhendo
   `ONOFRE_ESP32-BOILER_RELEASE_<versão>.bin`. No ESP32, a atualização por ficheiro não restringe a variante.
   Depois de reiniciar, a placa passa a pedir as atualizações seguintes como `ESP32-BOILER`.
2. **Por USB, no Dr Onofre (`/flash/`):** escolher «OnOfre Climate (ESP32 4MB)» e gravar
   **sem apagar a flash**, para manter a configuração.
3. **Por USB com PlatformIO:** `pio run -e ESP32_BOILER_RELEASE -t upload`.

Uma placa que fique na imagem de 4 MB continua a funcionar, mas sem os ecrãs próprios.
