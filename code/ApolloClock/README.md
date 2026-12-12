# ApolloClock

Firmware für einen Wemos D1 mini (ESP8266) mit DS3231-RTC, sechs Apollo-DA2000-Numitronstellen, TPIC6B595-Schieberegisterkette und Weboberfläche.

## Bauen und Hochladen

PlatformIO verwendet `COM6` für Upload und seriellen Monitor (115200 Baud).

```text
pio run -e d1
pio run -e d1 -t upload
pio run -e d1 -t uploadfs
pio device monitor -p COM6
```

`uploadfs` überträgt die Dateien aus `data/` auf LittleFS. Der Webserver stellt sie nach erfolgreicher WLAN-Verbindung bereit.

### OTA-Firmwareupload

Die Firmware startet den OTA-Dienst, sobald sie mit dem WLAN verbunden ist. Beim ersten Mal muss eine OTA-fähige Firmware über USB aufgespielt werden. Danach kann die Firmware über die OTA-Umgebung übertragen werden:

```text
pio run -e d1_ota -t upload --upload-port 192.168.1.37
```

Die OTA-Umgebung verwendet standardmäßig `192.168.1.37`; mit `--upload-port` kann die aktuelle IP angegeben werden. OTA ist in dieser Version nicht passwortgeschützt und sollte nur in einem vertrauenswürdigen lokalen Netzwerk verwendet werden.

## Erste WLAN-Einrichtung

Beim Start ohne gespeichertes WLAN öffnet der Wemos einen unverschlüsselten Access Point mit einem Namen der Form `ApolloClock-<Chip-ID>`. Die WLAN-Einrichtung erfolgt über das Captive Portal. Nach der Verbindung ist die Weboberfläche im Heimnetz unter `http://apolloclock.local/` oder der vom Router vergebenen IP-Adresse erreichbar.

Die Einstellungen werden in `/config.json` im LittleFS gespeichert. Voreingestellt sind die Zeitzone `Europe/Berlin` und der NTP-Server `pool.ntp.org`. Der DS3231 liefert die Zeit auch ohne WLAN; nach einer NTP-Synchronisierung wird er aktualisiert.

## Weboberfläche

- Uhrzeit und Status werden alle fünf Sekunden aktualisiert.
- Zeitzonen: Berlin, London, New York, Los Angeles, Tokio und UTC.
- Die Helligkeit aller sechs Stellen ist gemeinsam über den Web-Schieberegler einstellbar. Sie wirkt beim Ziehen sofort und wird beim Loslassen automatisch gespeichert. Die Firmware pulst die Segmentdaten mit 100 Hz über die Schieberegister; G/Output-Enable bleibt aktiviert.
- Ziffern-Fade: Bei einer geänderten Ziffer wird der bisherige Wert abgedunkelt und anschließend der neue Wert aufgehellt. Die Dauer ist von 0 bis 0,4 Sekunden je Phase einstellbar (maximal 0,8 Sekunden insgesamt); 0 schaltet den Fade aus. Die Einstellung wirkt sofort und wird beim Loslassen automatisch gespeichert. Die Trennpunkte blinken unabhängig davon weiter.
- NTP-Server und ein Wecker lassen sich konfigurieren.
- Der Wecker unterstützt einmalige Termine, tägliche Wiederholung oder ausgewählte Wochentage. Er klingelt in Intervallen, endet nach der eingestellten Dauer und kann über die Weboberfläche stummgeschaltet werden.
- Nach abgeschlossener Initialisierung gibt der Buzzer einen kurzen Bereitschaftston aus.

## Hardware vor dem Dauerbetrieb prüfen

- D3/GPIO0 muss während Reset/Boot zunächst HIGH bleiben. Die Firmware setzt ihn direkt nach dem Boot auf LOW, wodurch der MOSFET und der Buzzer ausgeschaltet werden. Ein kurzer Ton während Reset/Boot ist möglich.
- D8/GPIO15 muss beim Boot LOW sein. Der angeschlossene CMOS-Eingang darf den Pegel nicht nach HIGH ziehen.
- Vor dem Dauerbetrieb Segmentstrom, Gesamtstrom, Spannungsabfall und Belastbarkeit der TPIC6B595 prüfen. Die Numitron-Filamente sind für ungefähr 4,5 V vorgesehen.
- Die Registerreihenfolge und Segmentzuordnung nach dem Anschluss mit Testmustern überprüfen.
