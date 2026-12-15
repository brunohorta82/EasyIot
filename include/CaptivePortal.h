#pragma once
#include <Arduino.h>
// The captive portal page itself is webpanel/captive/portal.html, embedded as
// include/CaptivePortalHtml.h by tools/html_converter.py and streamed with its
// tokens filled by CaptiveTemplate.h. What is left here are the OTA pages.

const char REDIRECT_PAGE[] PROGMEM = "<!DOCTYPE html><html lang=\"en\"><head> <meta charset=\"UTF-8\"> <title>Atualização</title> <style>body{background-color: rgb(34, 34, 34); color: white; font-size: 18px; padding: 10px; font-weight: lighter;}</style> <script type=\"text/javascript\">function Redirect(){window.location=\"/\";}document.write(\"Atualização realizada com sucesso por favor aguarde 30 segundos para que o OnOfre fique ativo novamente.\"); setTimeout('Redirect()', 35000); </script></head><body></body></html>";
const char UPDATE_FAILED[] PROGMEM = "<!DOCTYPE html><html lang=\"en\"><head> <meta charset=\"UTF-8\"> <title>Atualização</title> <style>body{background-color: #cc0000; color: white; font-size: 18px; padding: 10px; font-weight: lighter;}</style> <script type=\"text/javascript\">function Redirect(){window.location=\"/\";}document.write(\"Atualização falhou. O firmware anterior continua ativo; tente novamente.\"); setTimeout('Redirect()', 10000); </script></head><body></body></html>";
