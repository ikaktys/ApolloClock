# ApolloClock – Projektplan

## Ziel

Eine Numitron-Uhr mit einem Wemos D1 mini (ESP8266), einem DS3231-RTC-Modul und sechs Apollo-DA2000-Anzeigen. Die Uhr soll nach dem Einschalten sofort die RTC-Zeit anzeigen, sich später per NTP synchronisieren lassen und über eine responsive Weboberfläche konfigurierbar sein.

## Hardware und Anschlüsse

### DS3231

- I2C am Wemos: D1 und D2
- Beim Start die Uhrzeit aus dem DS3231 lesen, damit die Uhr auch ohne WLAN läuft.
- Nach erfolgreicher WLAN-Verbindung NTP-Zeit abrufen und sowohl die Systemzeit als auch den DS3231 aktualisieren.
- Standardzeitzone: `Europe/Berlin`, einschließlich Sommer-/Winterzeit.

### TPIC6B595 und Anzeigen

| TPIC6B595-Signal | Wemos-Pin |
|---|---|
| G (Pin 9) | D6 |
| RCK (Pin 12) | D8 |
| SCK (Pin 13) | D5 |
| SER IN (Pin 3) | D7 |

Die Anzeigen sind als Open-Collector-Lasten mit gemeinsamer Anode an +5 V beschrieben. Bits 0–6 jedes Registers steuern die Segmente A–G. Bit 7 des zweiten und vierten Registers steuert jeweils einen Trennpunkt.

| Register | Anzeige |
|---|---|
| 1 | Erste Stundenstelle |
| 2 | Zweite Stundenstelle; Bit 7: Trennpunkt Stunden/Minuten |
| 3 | Erste Minutenstelle |
| 4 | Zweite Minutenstelle; Bit 7: Trennpunkt Minuten/Sekunden |
| 5 | Erste Sekundenstelle |
| 6 | Zweite Sekundenstelle |

Die Firmware ordnet die Ziffern innerhalb jedes Paares anhand der beobachteten Leserichtung zu. Die tatsächliche Reihenfolge der Register in der Schieberegisterkette und die Segmentzuordnung sollten mit Testmustern verifiziert werden.

### Buzzer

- Passiver Buzzer an D3, über einen MOSFET angesteuert.
- LOW an D3 sperrt den MOSFET und schaltet den Buzzer aus.
- Beim ESP8266 ist D3/GPIO0 ein Boot-Strapping-Pin und muss während Reset/Boot zunächst HIGH bleiben. Der Buzzer darf in dieser kurzen Phase aktiv sein.
- Direkt nach dem erfolgreichen Boot D3 als Ausgang konfigurieren und auf LOW setzen, bevor weitere Komponenten initialisiert werden.
- Nach abgeschlossener Initialisierung einen kurzen Bereitschaftston ausgeben.

### Vorab zu prüfende elektrische Punkte

- D8/GPIO15 ist ebenfalls ein Boot-Strapping-Pin und muss beim Start LOW bleiben. Laut aktueller Beschaltung führt D8 auf einen CMOS-Eingang. Prüfen, dass dieser Eingang hochohmig ist und keinen Pull-up besitzt; RCK erst nach der Initialisierung gezielt schalten.
- Die DA2000-Filamente sind für ungefähr 4,5 V vorgesehen. Widerstände/Strombegrenzung und Versorgung sind vor Dauerbetrieb zu prüfen.
- Gesamtstrom bei maximaler Anzeige, Spannungsabfall der USB-Versorgung und Belastbarkeit der TPIC6B595-Ausgänge messen.
- Zunächst statische Segmentansteuerung verwenden. Eine mögliche PWM-Dimmung erst nach Messung von Strom, Helligkeit und Verhalten der trägen Filamente bewerten.

## Software und Funktionen

### Laufzeit und Anzeige

- Plattform: PlatformIO, ESP8266, Arduino-Framework.
- Uhranzeige im 24-Stunden-Format.
- Die beiden Trennpunkte blinken im Halbsekundentakt.
- Die Anzeige wird beim Start zunächst deaktiviert, bis die Schieberegister definiert initialisiert sind.
- Die Helligkeit aller Stellen wird gemeinsam durch 100-Hz-Pulsung der Segmentdaten in der TPIC6B595-Kette geregelt; G/Output-Enable bleibt aktiviert. Der Web-Schieberegler wirkt sofort; beim Loslassen wird der Wert automatisch gespeichert.

### WLAN und NTP

- Bei der Ersteinrichtung einen offenen WLAN-Konfigurations-Access-Point mit Captive Portal starten.
- Nach erfolgreicher WLAN-Verbindung den Einrichtungs-Access-Point beenden.
- Bei einem vorübergehenden Verbindungsverlust im Hintergrund erneut verbinden und die Uhr mit dem DS3231 weiterlaufen lassen.
- Wenn noch kein WLAN eingerichtet ist oder keine Verbindung zustande kommt, das Einrichtungsportal erneut anbieten.
- Nach erfolgreicher Verbindung NTP verwenden und den DS3231 aktualisieren.
- Firmwareupdates über OTA im Heimnetz ermöglichen; ein erster OTA-fähiger Firmwarestand muss zuvor per USB installiert werden.

### Weboberfläche

- Responsive Darstellung für Mobilgeräte und Desktop.
- Die Weboberfläche ist nach der WLAN-Einrichtung im Heimnetz erreichbar.
- HTML, CSS und JavaScript getrennt im PlatformIO-`data`-Ordner ablegen und über LittleFS bereitstellen.
- JavaScript fragt Uhrzeit und Gerätestatus ungefähr alle fünf Sekunden über eine JSON-Schnittstelle ab.
- NTP-Server, Zeitzone und weitere Einstellungen dauerhaft als JSON-Datei in LittleFS speichern.
- In der ersten Version stehen Berlin, London, New York, Los Angeles, Tokio und UTC als Zeitzonen zur Auswahl.
- Die Weboberfläche ist zusätzlich unter `http://apolloclock.local/` erreichbar, sofern mDNS im Heimnetz funktioniert.

### Wecker

- Erste Version mit einem Wecker.
- Terminmodus: einmalig, an ausgewählten Wochentagen oder täglich.
- Weckdauer über die Weboberfläche einstellen; der Wecker darf nicht unbegrenzt weiterklingeln.
- Der Wecker gibt einen kurzen Signalton in Intervallen aus und verstummt spätestens nach der eingestellten Dauer.
- Zusätzlich eine Stumm-Schaltfläche in der Weboberfläche vorsehen, da es keine Hardware-Tasten gibt.
- Mehrere Wecker sowie zusätzliche Töne oder Melodien als spätere Erweiterung berücksichtigen.

## Umsetzungsschritte

1. PlatformIO-Projekt und benötigte Bibliotheken festlegen; LittleFS für Webdateien und Konfiguration einrichten.
2. DS3231 auslesen und die Uhrzeit auf der seriellen Schnittstelle prüfen.
3. TPIC6B595 einzeln und anschließend als Kette testen; Registerreihenfolge und Segmentmuster verifizieren.
4. Uhranzeige, Trennpunkte und Betrieb ohne WLAN mit RTC umsetzen.
5. Captive Portal, WLAN-Verbindung, NTP-Synchronisierung und Zeitzonenbehandlung integrieren.
6. Weboberfläche, JSON-Endpunkte und persistente Einstellungen ergänzen.
7. Wecker und Buzzersteuerung ergänzen.
8. Abschließende Tests für Bootverhalten, WLAN-Ausfall, RTC-Betrieb, Segmentstrom, Versorgungsspannung und Weckdauer durchführen.

## Abnahmekriterien

- Die Uhr zeigt nach dem Einschalten ohne WLAN die vom DS3231 gelieferte Zeit an.
- Die sechs Stellen und beide Trennpunkte sind korrekt zugeordnet; die Trennpunkte blinken im Halbsekundentakt.
- WLAN lässt sich über das offene Captive Portal einrichten; die Weboberfläche ist danach im Heimnetz erreichbar.
- NTP synchronisiert Systemzeit und DS3231 unter Berücksichtigung von `Europe/Berlin`.
- Einstellungen bleiben nach einem Neustart erhalten.
- Der Wecker unterstützt einmalige Termine, ausgewählte Wochentage und tägliche Wiederholung; er verstummt spätestens nach der eingestellten Dauer.
- Wemos und Anzeigen starten zuverlässig; Strom und Spannung liegen innerhalb der zulässigen Werte.
