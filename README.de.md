# Rumble Jungle: den Plattenspieler überallhin streamen (auch auf Sonos), mit einem ESP32-P4

[English](README.md) · **Deutsch**

[![Build](https://github.com/toothman/rumble-jungle/actions/workflows/build.yml/badge.svg)](https://github.com/toothman/rumble-jungle/actions/workflows/build.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)
[![ESP-IDF 5.5](https://img.shields.io/badge/ESP--IDF-5.5-red.svg)](https://docs.espressif.com/projects/esp-idf/en/v5.5.2/esp32p4/)
[![Home Assistant: MQTT discovery](https://img.shields.io/badge/Home%20Assistant-MQTT%20discovery-41BDF5.svg)](#home-assistant)
[![GitHub stars](https://img.shields.io/github/stars/toothman/rumble-jungle?style=social)](https://github.com/toothman/rumble-jungle/stargazers)

**Open-Source-Firmware und -Hardware, die einen Plattenspieler zu einem Netzwerk-Radiostream
für Sonos, Home Assistant, VLC und andere Player machen.** Kein Raspberry Pi, kein Sonos Port,
keine Cloud: ein ESP32-P4-Board, ein PCM1808-ADC-Modul und ein Ethernet-Kabel.

Der ESP32-P4 nimmt das Line-Signal deines Plattenspielers auf, schickt es durch einen
Rumpelfilter und einen parametrischen Equalizer, kodiert es als AAC und stellt es als
HTTP-Stream bereit. Sonos-Lautsprecher starten von selbst, wenn die Nadel aufsetzt, und stoppen,
wenn die Platte zu Ende ist. Über eine Web-Oberfläche und MQTT mit Home-Assistant-Discovery
lässt sich alles einstellen.

**Ein Eingang oder zwei:** Der Grundaufbau hat einen Stereo-Eingang. Mit einem zweiten
ADC-Modul kannst du zusätzlich zum Beispiel ein Kassettendeck anschließen; die Box bringt dann
die Quelle auf Sendung, die gerade spielt. Was sich dadurch ändert, steht unter
[Ein Eingang oder zwei](#ein-eingang-oder-zwei).

<p align="center">
  <img src="docs/screenshot-mobile.png" alt="Rumble-Jungle-Weboberfläche auf dem Handy, Aufbau mit einem Eingang: Pegelanzeige, parametrischer Equalizer und Auswahl des Sonos-Lautsprechers, um Vinyl auf Sonos zu streamen" width="100%">
</p>
<p align="center"><em>Die Weboberfläche eines Geräts mit einem Eingang: die Seiten Live, Sound und Connect.</em></p>

```
Plattenspieler (+ Phono-Vorverstärker) -> PCM1808 A --+
                                                      +--> ESP32-P4: Rumpelfilter -> EQ -> AAC
Optionale zweite Quelle ----------------> PCM1808 B --+              |                   |
                                                        Web-UI (Port 80)       HTTP-Stream (Port 8000)
                                                        MQTT -> Home Assistant -> Sonos, VLC, ...
                                                        Sonos-Fernsteuerung
```

**Inhalt:** [Funktionen](#funktionen) · [Ein Eingang oder zwei](#ein-eingang-oder-zwei) ·
[Warum](#warum-rumble-jungle) · [Hardware](#hardware) ·
[Verdrahtung](#verdrahtung) · [Lochrasterplatine und Gehäuse](#lochrasterplatine-und-gehäuse) ·
[Bauen und flashen](#bauen-und-flashen) · [Erster Start](#erster-start) ·
[Weboberfläche](#weboberfläche) · [Sonos](#für-sonos-nutzer) · [Songerkennung](#songerkennung) ·
[Home Assistant](#home-assistant) · [MQTT](#mqtt-topics) · [HTTP-API](#http-api) ·
[FAQ](#faq) · [Fehlersuche](#fehlersuche)

> **Stand:** gebaut und läuft auf einem Waveshare ESP32-P4-ETH (Chip-Rev. 3.2) mit echten
> PCM1808-Modulen, beide Eingänge getestet: Audioaufnahme, Ethernet, Weboberfläche, AAC-Stream
> mit mehreren Hörern, Bitratenwechsel im Betrieb, MQTT mit Home-Assistant-Discovery,
> Werksreset, Starten und Stoppen von Sonos-Lautsprechern (getestet mit Sonos-Software 98.1).
> Rückmeldungen und Korrekturen sind willkommen.

## Funktionen

- **Für Sonos gemacht.** Einmal in der Weboberfläche einen Lautsprecher auswählen. Danach
  startet er, wenn eine Platte läuft, und stoppt, wenn sie zu Ende ist – ohne TuneIn, Home
  Assistant oder Sonos-App.
- **Weiß, wann eine Platte läuft.** Die Signalerkennung meldet der Weboberfläche, MQTT und Home
  Assistant, ob Musik spielt.
- **Nennt den Song, wenn du willst.** Die Songerkennung zeigt Titel, Interpret und Cover des
  Songs, der gerade läuft: in der Weboberfläche, in Home Assistant und als Titel des Streams.
  Sie ist aus, bis du sie einschaltest, siehe [Songerkennung](#songerkennung).
- **Ein zweiter Eingang, wenn du ihn willst.** Mit zwei ADC-Modulen bringt *Auto* den Eingang
  auf Sendung, der gerade spielt. Du kannst die Quelle auch fest auf A oder B legen oder beide
  mischen. Das Umschalten blendet ohne Knackser über.
- **Klangformung.** Rumpelfilter 4. Ordnung, parametrischer 5-Band-Equalizer mit
  Live-Frequenzgang, Eingangs-Trim, Ausgangspegel, Auto-Headroom und ein weicher Limiter.
- **Weboberfläche.** Handytaugliche Single-Page-App auf Port 80: Pegelanzeigen, Equalizer,
  Eingänge, MQTT, Netzwerk, Firmware-Update. Sie steckt in der Firmware und braucht kein
  Internet.
- **Home Assistant ohne Bastelei.** MQTT-Discovery legt ein Gerät mit allen Einstellungen und
  Sensoren an. Die Broker-Verbindung lässt sich im Betrieb ändern.
- **Ethernet + PoE.** Feste Adresse oder DHCP, `rumble-jungle.local` über mDNS.
- **OTA-Updates** aus der Weboberfläche, mit automatischem Rollback, falls die neue Firmware
  nicht startet.

## Ein Eingang oder zwei

Beide Aufbauten nutzen dieselbe Firmware, dieselbe Lochrasterplatine und dieselbe Gehäusegröße.
Der zweite Eingang ist ein Zusatz: Du kannst heute mit einem Eingang bauen und den zweiten ADC
später einlöten.

| | Ein Eingang | Zwei Eingänge |
|---|---|---|
| Für | Einen Plattenspieler (oder eine andere einzelne Quelle) | Zwei Quellen, z. B. Plattenspieler und Kassettendeck |
| PCM1808-ADC-Module | 1 | 2 |
| Cinch-Buchsen | 2 | 4 |
| Platinenzeichnung | [`docs/perfboard-single.svg`](docs/perfboard-single.svg) | [`docs/perfboard.svg`](docs/perfboard.svg) |
| Gehäuse zum Drucken | [`box-single.stl`](hardware/stl/box-single.stl) | [`box.stl`](hardware/stl/box.stl) |
| Einstellung *Second input* (Seite Inputs) | aus, das ist der Standard | einschalten |
| Stream, Sonos-Auto-Play, Rumpelfilter, Equalizer, Home Assistant, OTA | ✓ | ✓ |
| Quellenwahl: Auto / A / B / Mix, Prioritätseingang, Überblenden | – | ✓ |
| Pegelanzeige, Name, Trim und Schwelle | für den einen Eingang | je Eingang |

Mit einem Eingang zeigen Weboberfläche und Home Assistant einen einzelnen Eingang und nichts
zur Quellenwahl. Alles in dieser Anleitung, was nur den zweiten Eingang betrifft, ist mit
**(zwei Eingänge)** markiert.

Ein Gerät, das mit Firmware 1.2 oder älter eingerichtet wurde, behält nach einem Update zwei
Eingänge; schalte *Second input* aus, wenn es nur einen ADC hat.

## Warum Rumble Jungle

Vinyl auf Netzwerklautsprecher zu bringen heißt meist: ein Sonos Port oder Five, oder ein
Raspberry Pi mit Icecast und Darkice. Rumble Jungle ist stattdessen eine kleine Box nur für
diesen Zweck:

- **Startet in Sekunden und hat keine SD-Karte**, die kaputtgehen kann. Zieh den Stecker, wann
  du willst.
- **Ein Kabel.** Strom und Netzwerk kommen beide über Ethernet (PoE); es gibt kein WLAN, das
  abbrechen kann.
- **Sie weiß, wann eine Platte läuft**, und schaltet deine Sonos-Lautsprecher mit der Musik ein
  und aus.
- **Für Vinyl gemacht:** Rumpelfilter, Equalizer und Limiter sind eingebaut.
- **Günstige, gängige Teile**; ein Lochraster-Layout und ein Gehäuse für den 3D-Drucker sind
  dabei.

## Hardware

| Teil | Ein Eingang | Zwei Eingänge | Hinweise |
|---|---|---|---|
| Waveshare **ESP32-P4-ETH-M** | 1 | 1 | ESP32-P4-ETH mit PoE-Modul. Versorgung über PoE oder USB-C. |
| **PCM1808**-ADC-Modul | 1 | 2 | Verbreitetes, günstiges I2S-Breakout, 24 Bit / 44,1 kHz. Das Platinenlayout ist für das violette **CJMCU-1808** (33,5 x 27 mm) gezeichnet. **Von jedem Modul müssen zwei Kondensatoren runter**, siehe [hier](#vor-dem-löten-zwei-kondensatoren-von-jedem-adc-modul-entfernen) |
| Cinch-Einbaubuchse | 2 | 4 | Links und rechts je Eingang |
| Lochrasterplatine 7 x 9 cm | 1 | 1 | 24 x 31 Löcher |
| Buchsenleiste 1 x 20, 8,5 mm hoch | 2 | 2 | Darauf steckt das ESP32-Board |
| Drossel 10 µH, Kondensator 100 µF, 2 x 33 Ω | 1 Satz | 1 Satz | Versorgungsfilter und Taktwiderstände, siehe [Lochrasterplatine und Gehäuse](#lochrasterplatine-und-gehäuse) |
| Phono-Vorverstärker | | | Nur für Plattenspieler ohne eingebauten Vorverstärker (MM-Tonabnehmer) |

Das Board hat kein WLAN; das Gerät hängt ausschließlich am Ethernet. Der Codec ES8311 auf dem
Board wird nicht benutzt.

## Verdrahtung

### Pinbelegung der Stiftleiste (Waveshare ESP32-P4-ETH)

Das Board hat eine Stiftleiste mit 2 x 20 Pins (Raspberry-Pi-Pico-Layout). Pin 1 liegt neben
der USB-C-Buchse. Die markierten Pins nutzt Rumble Jungle: Die Audiosignale liegen in der
linken Reihe, die Versorgung in der rechten. Mit einem Eingang gibt es nur ADC A, und GPIO19
bleibt frei.

```
                                              USB-C
                                         ┌────────────┐
                               GPIO54  1 │ ●        ● │ 40 VBUS
DATA B <- OUT von ADC B   ▶    GPIO19  2 │ ●        ● │ 39 VSYS   ◀ 5 V für die ADCs
                                  GND  3 │ ●        ● │ 38 GND    ◀ Masse für die ADCs
                               GPIO18  4 │ ●        ● │ 37 3V3_EN (offen lassen)
                               GPIO17  5 │ ●        ● │ 36 3V3    ◀ 3,3 V für die ADCs
                               GPIO16  6 │ ●        ● │ 35 GPIO20
                               GPIO15  7 │ ●        ● │ 34 GPIO21
                                  GND  8 │ ●        ● │ 33 GND
BCK    -> BCK von A und B ▶    GPIO14  9 │ ●        ● │ 32 GPIO22
                                GPIO6 10 │ ●        ● │ 31 GPIO23
DATA A <- OUT von ADC A   ▶     GPIO5 11 │ ●        ● │ 30 RUN (Reset)
LRCK   -> LRC von A und B ▶     GPIO4 12 │ ●        ● │ 29 GPIO26
                                  GND 13 │ ●        ● │ 28 GND
MCLK   -> SCK von A und B ▶     GPIO3 14 │ ●        ● │ 27 GPIO27
                                GPIO2 15 │ ●        ● │ 26 GPIO32
                            GPIO8 SCL 16 │ ●        ● │ 25 GPIO33
                            GPIO7 SDA 17 │ ●        ● │ 24 GPIO46
                                  GND 18 │ ●        ● │ 23 GND
                               GPIO24 19 │ ●        ● │ 22 GPIO47
                               GPIO25 20 │ ●        ● │ 21 GPIO48
                                         └────────────┘
                                            RJ45 / PoE
```

Die Pinbelegung stammt vom Bestückungsdruck im
[Datenblatt des Waveshare ESP32-P4-ETH](https://files.waveshare.com/wiki/ESP32-P4-ETH/ESP32-P4-ETH-datasheet.pdf).
Prüfe vor dem Verdrahten die Beschriftung auf deinem Board; alle GPIOs lassen sich in
`main/config.h` ändern.

### Verbindungen

Der ESP32 treibt die drei Taktleitungen, und der ADC läuft als Slave an diesem Takt. Ein
zweiter ADC teilt sich dieselben drei Taktleitungen und beide Versorgungen, die Eingänge
bleiben also samplesynchron; er braucht nur einen eigenen Pin für seine Daten. **Mit einem
Eingang verdrahtest du die Spalte von ADC A und ignorierst die letzte Spalte.**

| Signal | ESP32-P4-Pin (Stiftleiste) | PCM1808 **A** | PCM1808 **B** (zwei Eingänge) |
|---|---|---|---|
| Master-Takt 11,29 MHz | GPIO3 (14) | SCK | SCK |
| Bit-Takt 2,82 MHz | GPIO14 (9) | BCK | BCK |
| Wort-Takt 44,1 kHz | GPIO4 (12) | LRC | LRC |
| Audiodaten A | GPIO5 (11) | OUT | – |
| Audiodaten B | GPIO19 (2) | – | OUT |
| 5 V Analogversorgung | VSYS (39) | 5V | 5V |
| 3,3 V Digitalversorgung | 3V3 (36) | 3.3V | 3.3V |
| Masse | GND (38) | GND | GND |
| Format / Modus | – | FMT, MD0, MD1 -> GND | FMT, MD0, MD1 -> GND |
| Audioeingang | – | LIN, RIN, AGND <- Quelle A | LIN, RIN, AGND <- Quelle B |

```mermaid
flowchart LR
    subgraph ESP["ESP32-P4-ETH-M"]
        MCLK["GPIO3 MCLK"]
        BCK["GPIO14 BCK"]
        WS["GPIO4 LRCK"]
        DA["GPIO5 DATA A"]
        DB["GPIO19 DATA B"]
        P5["VSYS 5 V"]
        P3["3V3"]
        G["GND"]
    end
    subgraph A["PCM1808 A (Aux 1)"]
        A_SCK[SCK]; A_BCK[BCK]; A_LRC[LRC]; A_OUT[OUT]; A_5[5V]; A_3[3.3V]; A_G["GND, FMT, MD0, MD1"]
    end
    subgraph B["PCM1808 B (Aux 2), nur bei zwei Eingängen"]
        B_SCK[SCK]; B_BCK[BCK]; B_LRC[LRC]; B_OUT[OUT]; B_5[5V]; B_3[3.3V]; B_G["GND, FMT, MD0, MD1"]
    end
    MCLK --> A_SCK & B_SCK
    BCK --> A_BCK & B_BCK
    WS --> A_LRC & B_LRC
    A_OUT --> DA
    B_OUT --> DB
    P5 --- A_5 & B_5
    P3 --- A_3 & B_3
    G --- A_G & B_G
```

**Modus-Pins:** FMT = Low wählt das I2S-Format, MD0 = MD1 = Low wählt den Slave-Modus (der ADC
bekommt seine Takte vom ESP32). Viele Module ziehen diese Pins schon selbst auf Low; dann
bleiben sie offen. Manche Module beschriften den 3,3-V-Pin mit *VDD* und den 5-V-Pin mit *VCC*;
auf dem CJMCU-1808 steht für FMT *FMY*.

**Tipps zur Verdrahtung**

- Halte die Taktleitungen kurz (unter 10 cm). Ein 33-Ω-Serienwiderstand am ESP32-Ende von MCLK
  und BCK verringert Überschwinger. **(Zwei Eingänge)** Führe jeden Takt vom ESP32-Pin zu einem
  ADC und von dort weiter zum zweiten (Daisy-Chain), oder teile ihn direkt an der Stiftleiste.
- Sorge für eine solide gemeinsame Masse. Bei längeren Leitungen jede Taktleitung mit einer
  Masseleitung verdrillen.
- **Störungen:** Der PoE-Wandler ist ein Schaltregler. Führe die 5-V-Analogversorgung der ADCs
  über ein kleines LC-Filter (z. B. 10 µH + 100 µF) oder einen eigenen 5-V-LDO.
- Beim Plattenspieler gehört das Massekabel an den Phono-Vorverstärker, nicht an den ESP32.
- **(Zwei Eingänge)** Bleibt Eingang B stumm, während A funktioniert, siehe
  [Fehlersuche](#fehlersuche).

## Lochrasterplatine und Gehäuse

Alles passt auf eine gängige Hartpapier-Lochrasterplatine mit 7 x 9 cm (24 x 31 Löcher): Das
ESP32-Board steckt auf zwei Buchsenleisten, und das ADC-Modul wird mit seinen Stiftleisten
eingelötet. Alle Verbindungen sind Drähte auf der Lötseite; die Zeichnungen zeigen beide
Seiten.

### Vor dem Löten: zwei Kondensatoren von jedem ADC-Modul entfernen

> [!IMPORTANT]
> **Im Lieferzustand klingt das CJMCU-1808 dumpf: Es schneidet alles oberhalb von etwa 190 Hz
> ab.** Löte auf jedem Modul zwei kleine Kondensatoren aus, bevor du es einbaust. Das dauert
> eine Minute pro Modul, und ohne diesen Schritt hat der Stream fast keine Höhen.

<p align="center"><img src="docs/cjmcu-1808-capacitors.jpg" alt="PCM1808-ADC-Modul CJMCU-1808; die zwei Eingangskondensatoren, die entfernt werden müssen, sind rot eingekreist und sitzen neben den Widerständen mit der Aufschrift 103" width="100%"></p>

- **Welche Teile:** Zwischen den beiden Eingangs-Elkos (bei LIN / RIN) und dem Chip sitzt pro
  Kanal ein Widerstand mit der Aufschrift `103` (10 kΩ) und direkt daneben ein kleiner beiger,
  unbeschrifteter Kondensator. Die zwei rot eingekreisten Kondensatoren müssen raus.
- **Wie:** Die Lötspitze mit etwas Zinn quer über den Kondensator legen, kurz warten und ihn
  wegschieben. Die beiden Lötflächen bleiben offen. **Nicht brücken:** Der Kondensator liegt
  vom Signal nach Masse, eine Brücke würde den Eingang kurzschließen.
- **Was bleibt:** die Widerstände `103` und die drei beigen Kondensatoren auf der anderen Seite
  des Chips (sie gehören zur Versorgung).

Widerstand und Kondensator bilden einen Tiefpass vor dem ADC. Aus den gemessenen 190 Hz ergibt
sich ein Kondensator von etwa 100 nF; ein Filter, das nur Frequenzen oberhalb des Hörbereichs
fernhalten soll, bräuchte hier etwa 1 nF. Es sieht also nach einem falschen Wert auf dem Modul
aus. Der PCM1808 braucht den Kondensator nicht: Sein Datenblatt verlangt nur den
Koppelkondensator.

Gemessen an einem fertigen Gerät mit Testtönen am Eingang, relativ zu 1 kHz:

| Frequenz | Lieferzustand | Kondensatoren entfernt |
|---|---|---|
| 100 Hz | +13,6 dB | 0,0 dB |
| 4 kHz | −12,0 dB | −0,1 dB |
| 8 kHz | −18,4 dB | −0,1 dB |
| 16 kHz | −26,5 dB | −0,1 dB |

### Platine mit einem Eingang

<p align="center"><img src="docs/perfboard-single.svg" alt="Lochraster-Layout für den ESP32-P4-ETH und ein PCM1808-ADC-Modul: Bestückungsseite, Lötseite, Drahtfarben und Stückliste" width="100%"></p>

Elf Drähte, und keiner kreuzt einen anderen. Der ADC sitzt direkt über dem ESP32, seine
Signalleiste liegt in einer Flucht mit den ESP32-Pins, sodass die Taktdrähte etwa 5 mm lang
sind. Die beiden Versorgungsdrähte beginnen an der anderen Pinreihe des ESP32, verlassen den
Raum zwischen den beiden Reihen nach links und laufen an der linken Kante nach oben.

### Platine mit zwei Eingängen

<p align="center"><img src="docs/perfboard.svg" alt="Lochraster-Layout für den ESP32-P4-ETH und zwei PCM1808-ADC-Module: Bestückungsseite, Lötseite, Drahtfarben und Stückliste" width="100%"></p>

Dieselbe Platine, ergänzt um **ADC B** oberhalb von ADC A, nach rechts versetzt, sodass seine
Signalleiste direkt neben der zweiten Stiftleiste von A liegt: 3,3 V und Masse brauchen nur
einen kurzen Sprung. Von der Platine mit einem Eingang wandert
nichts; du kannst den zweiten ADC und seine sieben Drähte also später ergänzen.

### Hinweise für beide Platinen

- **Ausrichtung der Platine:** Aufdruck 1 bis 7 an der rechten Kante, Buchstaben A bis E an der
  unteren Kante. Der ESP32 belegt die letzten acht Reihen, seine RJ45-Buchse ragt über die
  linke Kante, und seine Pins 1 bis 20 zeigen zu den ADCs.
- Die I2S-Pins der Firmware sind für dieses Layout gewählt (GPIO3, 4, 5, 14 und 19).
- **MD0, MD1 und FMY** sind auf jedem Modul nach GND gebrückt (Slave-Modus, I2S-Format).
- **Von jedem Modul werden zwei Kondensatoren entfernt**, bevor es auf die Platine kommt,
  siehe [oben](#vor-dem-löten-zwei-kondensatoren-von-jedem-adc-modul-entfernen).
- Die 5-V-Versorgung der ADCs läuft über **L1 + C1**, die flach unter dem ESP32 liegen. L1
  liegt quer über dem 3,3-V-Draht, der auf der anderen Seite der Platine läuft.
  **R1/R2** (33 Ω, 1206 SMD) liegen auf der Lötseite in der einen freien Reihe zwischen ADC A
  und dem ESP32, in den Leitungen MCLK und BCK; eine einfache Drahtbrücke geht auch.
- **Die Buchsenleisten sind Pflicht.** Sie heben den ESP32 11 mm über die Platine. Das schafft
  Platz für L1, C1 und die Bauteile auf seiner Unterseite, und die Gehäuseöffnungen sind für
  diese Höhe gesetzt.
- Die Audioeingänge werden mit abgeschirmtem Kabel direkt an die Pins RIN / – / LIN der Module
  gelötet und führen zu den Cinch-Buchsen in der Rückwand.
- Die Zeichnungen erzeugt [`hardware/perfboard.py`](hardware/perfboard.py) aus dem vermessenen
  CJMCU-1808 (33,5 x 27 mm, Stiftleisten 25,4 mm auseinander). Das Skript weigert sich, ein
  Layout mit kreuzenden Drähten, kurzgeschlossenen Netzen oder über den Rand ragenden Teilen
  zu zeichnen. Die Platine selbst ist in [`hardware/layout.py`](hardware/layout.py)
  beschrieben.

### Gehäuse aus dem 3D-Drucker

<p align="center"><img src="docs/enclosure.png" alt="3D-gedrucktes Gehäuse für den ESP32-P4-Audiostreamer mit dem Rumble-Jungle-Logo auf dem Deckel" width="70%"></p>

Drucke den Deckel [`lid.stl`](hardware/stl/lid.stl) und eine von zwei Boxen:
[`box-single.stl`](hardware/stl/box-single.stl) für einen Eingang oder
[`box.stl`](hardware/stl/box.stl) für zwei. Sie unterscheiden sich nur in den Cinch-Löchern;
das Bild zeigt die Seite, die bei beiden gleich ist. Die Box (außen 90 x 99 x 44 mm) hat:

- eine Öffnung für die RJ45-Buchse (LAN / PoE) und eine für USB-C;
- Cinch-Löcher in der Rückwand: zwei, beschriftet mit AUX, L / R (ein Eingang), oder vier,
  beschriftet mit AUX 1 / AUX 2, L / R (zwei Eingänge);
- vier Abstandshalter für die Platine (selbstschneidende Schrauben M3 x 6). Sie passen zu den
  Befestigungslöchern der Platine, 58,4 x 83,1 mm auseinander. **Miss deine Platine vor dem
  Drucken nach**; weicht sie ab, ändere `HOLE_DY`, `GRID_X0` und `GRID_Y0` in
  [`hardware/layout.py`](hardware/layout.py);
- einen Deckel mit dem Rumble-Jungle-Logo, gehalten von vier selbstschneidenden Schrauben
  M3 x 10.

Drucke Box und Deckel in PLA oder PETG mit 0,2 mm Schichthöhe und ohne Stützen: die Box mit der
Öffnung nach oben, den Deckel mit dem Logo nach oben. Für ein zweifarbiges Logo das Filament
bei 2,4 mm wechseln.

Zusammenbau: Alles außer dem ESP32 einlöten. Mit den Cinch-Löchern hinten liegt die
Ethernet-Öffnung links, wie in den Zeichnungen. Die Platine etwa 1 cm links von ihrem Platz in
die Box absenken, nach rechts unter die zwei Deckelschrauben-Sockel schieben und
festschrauben. Zuletzt den ESP32 aufstecken (seine Kante verdeckt die beiden vorderen
Schrauben), dann die Cinch-Buchsen einsetzen.

So addieren sich die Höhen, gemessen von der Außenseite des Bodens:

| Ebene | Höhe |
|---|---|
| Boden | 2,0 mm |
| Abstandshalter, Unterseite der Platine | 7,0 mm |
| Oberseite der Platine | 8,6 mm |
| Unterseite des ESP32 (8,5 mm Buchsenleiste + 2,5 mm Kunststoff der Stiftleiste) | 19,6 mm |
| RJ45-Buchse und ihre Öffnung | 21 bis 35 mm |
| Oberkante der Wände | 41,0 mm |

Die Box ist parametrisch. Ändere die Werte am Anfang von
[`hardware/enclosure.py`](hardware/enclosure.py) (zum Beispiel `RCA_HOLE_D` für das Gewinde
deiner Cinch-Buchsen, Standard 8 mm, oder `IN_Z` für die Innenhöhe) und erzeuge sie neu. Sind
deine Buchsenleisten niedriger oder höher, setze `ESP_STACK` in `layout.py`, und die Öffnungen
wandern mit:

```sh
python3 -m venv .venv && .venv/bin/pip install -r hardware/requirements.txt
.venv/bin/python hardware/enclosure.py    # schreibt hardware/stl/*.stl
python3 hardware/perfboard.py             # schreibt docs/perfboard.svg und perfboard-single.svg
```

## Bauen und flashen

Benötigt **ESP-IDF 5.5.2 oder neuer** (5.5.0 und 5.5.1 unterstützen die Chip-Revision 3 des
ESP32-P4 nicht).

```sh
idf.py set-target esp32p4
idf.py build flash monitor
```

Die Komponenten `esp_audio_codec` und `mdns` werden beim ersten Build automatisch geladen. Vor
dem Bauen gibt es nichts zu konfigurieren: Alle Benutzereinstellungen liegen im Flash und
werden in der Weboberfläche bearbeitet. Pins und strukturelle Konstanten (Zahl der EQ-Bänder,
Abtastrate) stehen in `main/config.h`.

Die Firmware ist für die ESP32-P4-Chip-Revision 3.0 oder neuer gebaut (aktuelle
Waveshare-Boards kommen mit v3.x; die Revision steht im Boot-Log und in der Ausgabe von
`esptool.py chip_id`). Frühe Boards mit Revision < 3 brauchen `esp_audio_codec` < 2.6 in
`main/idf_component.yml` und die Option `ESP32P4_SELECTS_REV_LESS_V3` in `sdkconfig.defaults`.

## Erster Start

1. Ethernet anschließen (PoE oder Strom über USB-C). Das Gerät holt sich eine Adresse per DHCP.
2. **http://rumble-jungle.local/** öffnen. Oder die IP im Router nachsehen oder im seriellen
   Log, das die Adressen von Weboberfläche und Stream ausgibt.
3. **(Zwei Eingänge)** Auf der Seite **Inputs** *Second input* einschalten. Ein neues Gerät
   startet mit einem Eingang.
4. Auf der Seite **Inputs** dem Eingang einen Namen geben und seine Signalschwelle setzen:
   etwas abspielen, die Pegelanzeige beobachten und die gelbe Marke zwischen Grundrauschen und
   Musikpegel legen.
5. **http://&lt;ip&gt;:8000/stream.aac** in VLC abspielen, um den Stream zu prüfen.
6. Sonos: auf der Seite **Connect** deinen Lautsprecher auswählen, siehe
   [Für Sonos-Nutzer](#für-sonos-nutzer).
7. Optional: auf der Seite **Connect** MQTT einschalten. Home Assistant findet das Gerät von
   selbst.

Gib dem Board eine feste Adresse (DHCP-Reservierung oder statische IP auf der Seite Connect),
damit sich die Stream-Adresse nie ändert.

## Weboberfläche

<p align="center"><img src="docs/screenshot-desktop.png" alt="Rumble-Jungle-Weboberfläche auf dem Desktop, Aufbau mit zwei Eingängen: aktive Quelle, Quellenwahl, zwei Pegelanzeigen, Stream-Adresse und der Knopf, der den Sonos-Lautsprecher stoppt" width="100%"></p>
<p align="center"><em>Die Live-Seite eines Geräts mit zwei Eingängen. Mit einem Eingang gibt es
eine Pegelanzeige und keine Quellenwahl, wie im Bild ganz oben.</em></p>

Die Oberfläche selbst ist englisch; die Bezeichnungen unten entsprechen dem, was du dort siehst.

| Seite | Was du dort tun kannst |
|---|---|
| **Live** | Sehen, was auf Sendung ist, Pegelanzeige, Stream-Adresse mit Kopierknopf, Zahl der Hörer, Sonos-Lautsprecher starten oder stoppen; Titel, Interpret und Cover des Songs, wenn die Songerkennung an ist. **(Zwei Eingänge)** Quelle umschalten (Auto / A / B / Mix) |
| **Sound** | Equalizer mit Frequenzgang (ein Band antippen, um Frequenz und Q einzustellen), Rumpelfilter, Ausgangspegel, Auto-Headroom, Clipping-Anzeige |
| **Inputs** | Name des Eingangs, Trim, Signalschwelle über der Pegelanzeige, Ein- und Ausschaltverzögerung des Signals, zweiter Eingang an oder aus. **(Zwei Eingänge)** Prioritätseingang und Überblendzeit |
| **Connect** | Sonos-Lautsprecher, Auto-Play und Auto-Stop; MQTT-Broker, Zugangsdaten, Topics, Gerätename; Hostname, DHCP oder statische IP; Songerkennung und ihr API-Schlüssel |
| **System** | Stream-Bitrate und Sendername, Geräteinfo, Firmware-Update, Neustart, Werksreset |

Änderungen werden sofort gespeichert. Änderungen über MQTT oder Home Assistant erscheinen
innerhalb einer Sekunde in einem offenen Browser. Netzwerkänderungen wirken nach einem
Neustart; die Oberfläche bietet ihn an.

## Signalerkennung

Der Eingang gilt als **spielend**, wenn sein Pegel für die Dauer der Einschaltverzögerung
(*signal on*, Standard 1,5 s) über seiner Schwelle bleibt. Er gilt als **still** nach der
Ausschaltverzögerung (*signal off*, Standard 20 s; das überbrückt die Pausen zwischen den
Titeln). Gemessen wird nach dem Eingangs-Trim. Daran hängt, wann dein Sonos-Lautsprecher
startet und stoppt und was Home Assistant als *Signal* sieht.

## Quellenwahl (zwei Eingänge)

Mit einem Eingang gibt es nichts auszuwählen: Er ist immer auf Sendung. Ist *Second input*
eingeschaltet, bietet die Live-Seite vier Modi:

| Modus | Verhalten |
|---|---|
| **Auto** (Standard) | Der Eingang, der spielt, bleibt auf Sendung, bis er still wird; es gibt keine Unterbrechungen. Hört er auf und der andere Eingang spielt, schaltet der Mixer um. Starten beide gleichzeitig, gewinnt der Prioritätseingang. |
| **Input A / B** | Immer dieser Eingang. |
| **Mix** | Beide Eingänge summiert (jeder mit seinem Trim); der weiche Limiter fängt Übersteuerungen ab. |

## Für Sonos-Nutzer

Öffne die Seite **Connect**. Das Gerät sucht im Netzwerk nach Sonos-Lautsprechern; wähle einen
aus der Liste. Das ist alles:

| Situation | Was passiert |
|---|---|
| Eine Platte startet | Der Lautsprecher beginnt, den Stream zu spielen. Antwortet er nicht, versucht es das Gerät noch zweimal im Abstand von 5 s. |
| Die Platte ist zu Ende | Der Lautsprecher stoppt nach der Ausschaltverzögerung, aber nur, wenn er noch den Rumble-Jungle-Stream spielt. Fernsehton oder andere Musik wird nie gestoppt. |
| Du stoppst den Lautsprecher oder spielst während einer Platte etwas anderes | Das wird respektiert. Der Lautsprecher startet erst mit der nächsten Platte (oder der nächsten Seite) wieder. |
| Der Lautsprecher ist in einer Gruppe oder einem Stereopaar | Die ganze Gruppe spielt. |
| Der Lautsprecher bekommt eine neue IP-Adresse | Er wird über seine Kennung wiedergefunden. |

- **Auto-Play übernimmt den Lautsprecher**, auch wenn er gerade etwas anderes spielt: Nadel
  runter, Musik an. Schalte *Start when a record plays* aus, wenn du lieber selbst startest.
- *Play now* und *Stop* auf der Seite Connect und der Knopf auf der Live-Seite steuern den
  Lautsprecher von Hand. Der Sendername von der Seite **System** ist das, was die Sonos-App
  anzeigt.
- **(Zwei Eingänge)** „Eine Platte läuft" heißt: Signal auf dem Eingang, der auf Sendung ist.
  Ist die Quelle fest auf Eingang A gelegt, startet Musik auf Eingang B den Lautsprecher nicht.
- **Lautsprecher in einem anderen Netz (VLAN)** findet die Suche nicht. Öffne *Enter IP address
  manually* und trage die Adresse des Lautsprechers ein; das funktioniert, wenn dein Router das
  Gerät den Lautsprecher auf Port 1400 und den Lautsprecher das Gerät auf Port 8000 erreichen
  lässt.
- Sonos-Ace-Kopfhörer lassen sich nicht auswählen; sie sind nicht Teil des Sonos-Netzwerks.
- Ohne ausgewählten Lautsprecher ist die Funktion aus, und das Gerät sendet nichts an deine
  Lautsprecher.

Das Gerät spricht direkt über die lokale UPnP-Schnittstelle (Port 1400) mit den Lautsprechern,
dieselbe, die auch die Sonos-App nutzt. Es sind weder ein Konto noch eine Cloud im Spiel.

## Songerkennung

Rumble Jungle kann herausfinden, welcher Song gerade läuft, so wie Shazam, und Titel,
Interpret, Album und Cover anzeigen:

| Wo | Was |
|---|---|
| Weboberfläche | Titel, Interpret, Album, Jahr und Cover auf der Seite Live |
| Home Assistant, MQTT | Sensoren für Titel, Interpret und Album, dazu das Cover als Bild |
| Stream | „Interpret - Titel" für Player, die den Titel eines Radiostreams anzeigen |

> **Neu.** Auf einem Gerät mit einem echten AudioTag-Schlüssel getestet: Erkennung, Cover und
> der Titel im Stream funktionieren. Noch nicht geprüft: wie gut die Pausen zwischen den
> Titeln über ganze Platten gefunden werden, die Entitäten in Home Assistant und was die
> Sonos-App anzeigt. Bitte melde, was du siehst.

**Sie ist ab Werk aus, weil sie Audio ins Internet schickt.** Solange sie an ist:

- 12 Sekunden von jedem Titel gehen an [AudioTag](https://audiotag.info), den
  Erkennungsdienst.
- Interpret und Album gehen an [MusicBrainz](https://musicbrainz.org), das das Cover kennt.
  Das Bild selbst lädt dein Browser oder Home Assistant aus dem Cover Art Archive.

Solange sie aus ist, stellt das Gerät keine dieser Anfragen, und der Stream ist genau der,
der er vorher war.

### Einrichten

1. Lege ein kostenloses Konto bei [user.audiotag.info](https://user.audiotag.info) an und
   kopiere deinen API-Schlüssel.
2. Öffne die Seite **Connect**, füge den Schlüssel bei *AudioTag API key* ein und schalte
   *Song recognition* ein.
3. Leg eine Platte auf. Der Name erscheint etwa 20 bis 30 Sekunden nach Beginn des Songs.

AudioTag zählt die Sekunden Audio, die du schickst. 3 Stunden pro Monat sind kostenlos, das
sind etwa 900 Songs zu je 12 Sekunden oder rund 75 LPs. 12 Sekunden sind das Minimum, das
AudioTag annimmt; ein kürzerer Ausschnitt wird abgelehnt und trotzdem gezählt. Darüber hinaus berechnet AudioTag
nur etwas, wenn du Guthaben gekauft hast.

### So funktioniert es

- **Ein neuer Titel** ist Musik, die wiederkommt, nachdem es mindestens eine Sekunde leise war:
  die Pause zwischen zwei Songs oder das Aufsetzen der Nadel. Leise heißt 25 dB unter der
  Musik, die gerade lief, denn die Rille zwischen zwei Songs knistert lauter als die
  Signalschwelle. Das Gerät wartet 3 Sekunden, nimmt 12 Sekunden auf und schickt sie los.
- **Nicht gefunden?** Es versucht es noch zweimal im Abstand von 20 Sekunden, mit einer
  anderen Stelle des Songs.
- **AudioTag lehnt ab** (falscher Schlüssel, Kontingent aufgebraucht)? Das Gerät fragt eine
  Stunde lang nicht mehr, weil auch ein abgelehnter Ausschnitt vom Kontingent abgeht. Ein
  neuer Schlüssel, Aus- und Einschalten der Songerkennung oder der runde Pfeil auf der Seite
  Live beenden die Pause.
- **Mehrere Alben?** AudioTag nennt jedes Album, auf dem ein Song erschienen ist. Das älteste
  gewinnt; das ist meist das Originalalbum und keine Compilation.
- **Cover.** MusicBrainz wird nach Interpret und Album durchsucht. Passt nichts, wird der Song
  ohne Cover angezeigt.
- **Die Platte ist zu Ende:** Der Song verschwindet zusammen mit dem Signal.
- **(Zwei Eingänge)** Kommt ein anderer Eingang auf Sendung, zählt das als neuer Titel.
- Der runde Pfeil neben dem Song auf der Seite Live erkennt den aktuellen Song noch einmal.

### Grenzen

- Platten ohne Pausen (Live-Alben, DJ-Mixe) werden einmal pro Seite erkannt. Für die Songs
  dazwischen gibt es den runden Pfeil.
- Eine sehr leise Stelle kann wie eine Pause aussehen. Dann wird der Song ein zweites Mal
  erkannt, was weitere 12 Sekunden des Kontingents kostet.
- Seltene Pressungen, Live-Aufnahmen und klassische Musik werden oft nicht gefunden.
- Das Cover wird über den Namen gesucht; es kann also fehlen oder eine andere Ausgabe zeigen.
- Was ein Player mit dem Titel im Stream macht, entscheidet er selbst. Ob die Sonos-App ihn
  anzeigt, ist noch nicht getestet; das Cover kommt in der Sonos-App in keinem Fall an.
- Die Zeiten (12-s-Ausschnitt, 3 Versuche und so weiter) stehen in `main/config.h`.

## Home Assistant

Schalte MQTT in der Weboberfläche ein und trage deinen Broker ein (z. B.
`mqtt://homeassistant.local:1883` mit dem Benutzer des Mosquitto-Add-ons). Ein Gerät **Rumble
Jungle** erscheint automatisch (Home Assistant 2025.10 oder neuer):

| Entität | Typ | Zweck |
|---|---|---|
| Signal | Binärsensor | An, solange Musik spielt |
| Active Source | Sensor | Name des Eingangs auf Sendung oder `None`; mit zwei Eingängen auch `Mix` |
| *Aux 1* Level | Sensor | Eingangspegel in dBFS |
| *Aux 1* Signal | Binärsensor | Der Eingang spielt |
| *Aux 1* Trim, *Aux 1* Threshold | Zahl | Eingangsverstärkung und Erkennungsschwelle |
| Input A Name | Text | Den Eingang umbenennen |
| Signal On Delay, Signal Off Delay | Zahl | Zeiten der Signalerkennung |
| Equalizer, EQ 1…5 Gain / Frequency / Q | Schalter, Zahl | Equalizer |
| Reset Equalizer | Taster | Alle Bänder linear, Standardfrequenzen |
| Rumble Filter, Rumble Filter Frequency | Schalter, Zahl | Rumpelfilter |
| Output Gain, Auto Headroom | Zahl, Schalter | Ausgangspegel |
| Stream Bitrate, Stream Name | Auswahl, Text | Stream-Einstellungen |
| Sonos Auto Play, Sonos Auto Stop | Schalter | Den ausgewählten Sonos-Lautsprecher mit der Musik starten und stoppen |
| Clipping | Binärsensor | Der Limiter arbeitet (Pegel senken) |
| Listeners | Sensor | Verbundene Player |
| Active Input | Sensor (Enum) | `a` oder `none` (mit zwei Eingängen auch `b`, `mix`), praktisch für Automationen |
| Song Recognition | Schalter | Songerkennung an oder aus (der API-Schlüssel wird in der Weboberfläche eingetragen) |
| Stream URL, IP Address, Uptime | Sensor | Diagnose |
| Restart | Taster | Das Gerät neu starten |

**(Zwei Eingänge)** Diese Entitäten kommen hinzu, wenn *Second input* eingeschaltet wird, und
verschwinden wieder, wenn es ausgeschaltet wird:

| Entität | Typ | Zweck |
|---|---|---|
| *Aux 2* Level, *Aux 2* Signal | Sensor, Binärsensor | Pegel und Spielzustand von Eingang B |
| *Aux 2* Trim, *Aux 2* Threshold, Input B Name | Zahl, Text | Einstellungen von Eingang B |
| Source Mode | Auswahl | Auto / Input A / Input B / Mix |
| Priority Input | Auswahl | Eingang, der im Auto-Modus gewinnt |
| Crossfade Time | Zahl | Wie lange das Umschalten zwischen den Eingängen dauert |

Diese Entitäten kommen hinzu, wenn *Song recognition* eingeschaltet wird, und verschwinden
wieder, wenn es ausgeschaltet wird:

| Entität | Typ | Zweck |
|---|---|---|
| Song Title, Song Artist, Song Album | Sensor | Der Song, der gerade läuft; `unknown`, wenn keiner bekannt ist. Song Title trägt Jahr, Cover-Adresse und Zustand als Attribute |
| Song Cover | Bild | Das Cover des Albums, oder das Bild einer Schallplatte, wenn es keins gibt |

Die Geräteseite verlinkt auf die Weboberfläche. Die Namen der Entitäten folgen den
Eingangsnamen, die du vergibst (`Aux 1` und `Aux 2` sind die Standardnamen).

### Beispiel-Automationen

Sonos-Lautsprecher brauchen keine Automation, siehe [Für Sonos-Nutzer](#für-sonos-nutzer). Für
andere Player: die Wohnzimmerlautsprecher starten, wenn eine Platte läuft, und stoppen, wenn
sie zu Ende ist:

```yaml
alias: Rumble Jungle startet Wohnzimmer
triggers:
  - trigger: state
    entity_id: binary_sensor.rumble_jungle_signal
    to: "on"
actions:
  - action: media_player.play_media
    target:
      entity_id: media_player.living_room
    data:
      media_content_id: "http://192.168.1.50:8000/stream.aac"
      media_content_type: music
```

```yaml
alias: Rumble Jungle stoppt Wohnzimmer
triggers:
  - trigger: state
    entity_id: binary_sensor.rumble_jungle_signal
    to: "off"
actions:
  - action: media_player.media_stop
    target:
      entity_id: media_player.living_room
```

**(Zwei Eingänge)** Nur Eingang A folgen: `sensor.rumble_jungle_active_input` mit `to: "a"`
verwenden.

Behandelt Sonos den Stream wie eine Datei und stoppt, übergib ihn stattdessen als Radiostream:
`x-rincon-mp3radio://192.168.1.50:8000/stream.aac`. Rechne auf Sonos mit ein paar Sekunden
Verzögerung; sie kommt von der internen Pufferung.

## MQTT-Topics

Jeder MQTT-Client kann dieselben Topics nutzen. Unterhalb des Basis-Topics (Standard
`rumble_jungle`):

| Topic | Richtung | Inhalt |
|---|---|---|
| `status` | Gerät -> | `online` / `offline` (retained, Last Will) |
| `signal` | Gerät -> | `ON` / `OFF`: Musik spielt |
| `active_source` | Gerät -> | Eingangsname oder `None`; mit zwei Eingängen auch `Mix` |
| `active_input` | Gerät -> | `a`, `none`; mit zwei Eingängen auch `b`, `mix` |
| `in_a_signal`, `in_b_signal` | Gerät -> | `ON` / `OFF` je Eingang |
| `in_a_level`, `in_b_level` | Gerät -> | dBFS, alle 5 s bei Änderung |
| `clipping` | Gerät -> | `ON` / `OFF` |
| `listeners`, `stream_url`, `ip`, `uptime` | Gerät -> | |
| `song` | Gerät -> | Der Song als JSON: `{"state", "title", "artist", "album", "year", "cover"}`. `state` ist `off`, `idle`, `listening`, `identifying`, `found`, `not_found` oder `error` |
| `song_cover` | Gerät -> | Adresse des Covers, oder des Bildes einer Schallplatte, wenn es keins gibt |
| `<Einstellung>` | Gerät -> | Aktueller Wert (retained) |
| `<Einstellung>/set` | -> Gerät | Neuer Wert |
| `eq_reset/set`, `restart/set` | -> Gerät | `PRESS` |

Einstellungen: `in_a_name`, `in_a_trim`, `in_a_threshold`, `signal_on_ms`, `signal_off_ms`,
`rumble`, `rumble_freq`, `eq`, `eq<N>_gain`, `eq<N>_freq`, `eq<N>_q`, `output_gain`,
`auto_headroom`, `bitrate`, `stream_name`, `sonos_autoplay`, `sonos_autostop`, `song_enabled`.

**(Zwei Eingänge)** `source_mode` (`Auto`, `Input A`, `Input B`, `Mix`; oder `auto`, `a`, `b`,
`mix`), `priority`, `xfade_ms`, `in_b_name`, `in_b_trim`, `in_b_threshold`. Mit einem Eingang
gibt es diese Topics zwar, sie bewirken aber nichts, und `in_b_signal` bleibt `OFF`.

Der Sonos-Lautsprecher, der zweite Eingang (`two_inputs`) und der AudioTag-API-Schlüssel
werden in der Weboberfläche eingestellt.

```
rumble_jungle/source_mode/set   -> Mix        (zwei Eingänge)
rumble_jungle/eq2_gain/set      -> 3.5
rumble_jungle/rumble/set        -> ON
```

Werte außerhalb des erlaubten Bereichs werden begrenzt. Das State-Topic meldet immer den Wert,
der tatsächlich gilt.

## HTTP-API

Die Weboberfläche nutzt eine kleine JSON-API, die du auch aus Skripten verwenden kannst:

| Anfrage | Zweck |
|---|---|
| `GET /api/status` | Live-Status: aktive Quelle, Pegel des einen oder der zwei Eingänge, Hörer, Netzwerk, MQTT- und Sonos-Zustand, der Song |
| `GET /api/settings` | Alle Einstellungen plus Metadaten (Bereiche, Optionen) |
| `PATCH /api/settings` | Einstellungen ändern: `{"rumble": true, "eq2_gain": 3.5}`. `{"two_inputs": true}` schaltet den zweiten Eingang ein |
| `POST /api/eq/reset` | Equalizer linear |
| `GET /api/sonos` | Ergebnis der letzten Lautsprechersuche: `{"scanning", "scanned", "speakers": [{"name", "ip", "uuid"}]}` |
| `POST /api/sonos/scan` | Nach Sonos-Lautsprechern suchen (dauert etwa 3 s, `GET /api/sonos` abfragen) |
| `POST /api/sonos/play`, `POST /api/sonos/stop` | Den Stream auf dem ausgewählten Lautsprecher starten oder stoppen; `409`, wenn keiner ausgewählt ist |
| `POST /api/song/identify` | Den Song, der gerade läuft, jetzt noch einmal erkennen; `409`, wenn die Songerkennung aus ist oder nichts spielt. Ein optionaler Body `{"seconds": 20}` schickt einen längeren Ausschnitt (12 bis 30 s); das kann bei einem Song helfen, der nicht gefunden wird |
| `POST /api/restart` | Neustart |
| `POST /api/factory_reset` | Alle Einstellungen löschen, Body `{"confirm": "RESET"}` |
| `POST /api/ota` | Firmware-Image als roher Request-Body |

```sh
curl -X PATCH http://rumble-jungle.local/api/settings -d '{"eq2_gain":3.5}'
curl -X POST http://rumble-jungle.local/api/sonos/play
curl --data-binary @build/rumble_jungle.bin http://rumble-jungle.local/api/ota
```

Der Sonos-Lautsprecher ist eine Einstellung wie jede andere: `sonos_ip`, `sonos_name` und
`sonos_uuid` (setze alle drei aus einem Eintrag von `GET /api/sonos`, oder nur `sonos_ip` und
leere die anderen beiden). `/api/status` meldet `"sonos": {"state", "error"}` mit den Zuständen
`idle`, `starting`, `playing`, `stopping` und `error`.

Die Songerkennung wird mit `song_enabled` und `song_api_key` eingeschaltet; der Schlüssel wird
nie zurückgegeben, `song_api_key_set` sagt, ob einer gesetzt ist. `/api/status` meldet
`"song": {"enabled", "state", "title", "artist", "album", "year", "cover", "error"}`.

Der Stream selbst liegt auf Port 8000: `http://<ip>:8000/stream.aac` (ADTS AAC-LC, stereo). Bis
zu 4 Player können gleichzeitig hören.

## Audioverarbeitung

```
Ein Eingang:    ADC A -> Trim -> Rumpelfilter -> Equalizer -> Ausgangspegel -> weicher Limiter -> AAC

Zwei Eingänge:  ADC A -> Trim -+
                               +-> Quellenwahl / Überblenden -> Rumpelfilter -> ... -> AAC
                ADC B -> Trim -+
```

- **Rumpelfilter:** Butterworth-Hochpass 4. Ordnung (24 dB/Oktave), Standard 20 Hz. Entfernt
  Infraschall von welligen Platten und Tonarmbewegungen.
- **Equalizer:** 5 Bänder. Das erste Band ist ein Low-Shelf, das letzte ein High-Shelf, die
  übrigen sind Glockenfilter. Standardfrequenzen: 60, 250, 1000, 4000, 12000 Hz.
- **Auto-Headroom:** senkt den Ausgangspegel um die größte EQ-Anhebung, damit ein angehobener
  Bass das Signal nicht übersteuert.
- **Weicher Limiter:** Oberhalb von −1 dBFS wird das Signal sanft komprimiert, statt hart zu
  clippen.
- Einstellungsänderungen werden über einen Audioblock (~23 ms) übergeblendet, sodass ein
  bewegter Regler nicht knackt. Die Verarbeitung läuft in 32-Bit-Float auf dem vollen
  24-Bit-Eingangssignal.
- **Bitrate:** 128 bis 320 kbit/s (Standard 192). Änderungen wirken sofort; die Player spielen
  weiter.

Zahl der Bänder, Standardfrequenzen und Q-Werte sowie alle erlaubten Bereiche stehen in
`main/config.h`. Wenn du `EQ_BANDS` änderst, werden die gespeicherten Audioeinstellungen auf
die Standardwerte zurückgesetzt.

## Firmware-Update

Öffne in der Weboberfläche **System -> Firmware update** und lade `build/rumble_jungle.bin`
hoch. Das Gerät startet in die neue Firmware. Sie gilt als in Ordnung, sobald Audio läuft und
das Netzwerk steht. Stürzt sie ab oder kommt sie innerhalb von 60 s nicht so weit, kehrt der
Bootloader zur vorherigen Version zurück.

## Die Weboberfläche ändern

Die Quellen der Oberfläche liegen in `web/` (`index.html`, `app.js`, `app.css` mit Tailwind CSS
v4). Die Firmware bettet das gzip-komprimierte Build-Ergebnis aus `main/www/` ein. Es ist
eingecheckt, ein normaler Firmware-Build braucht also weder Node.js noch Internet. Nach
Änderungen in `web/` ausführen:

```sh
./tools/build_web.sh
```

Das Skript lädt beim ersten Aufruf die eigenständige Tailwind-CLI (kein Node.js nötig) und
schreibt `main/www/*.gz`. Die CI schlägt fehl, wenn die eingecheckten Dateien nicht zu den
Quellen passen.

Um ohne Hardware an der Oberfläche zu arbeiten, liefert `python3 tools/mock_ui.py` das
Verzeichnis `web/` mit einem simulierten Gerät unter http://localhost:8080/ aus. Die
Screenshots in `docs/` stammen daraus.

## Tests

```sh
./test/run.sh                 # Host-Tests (reines C, kein ESP-IDF nötig), laufen auch in der CI
python3 tools/mock_sonos.py   # ein Sonos-Haushalt, um die Sonos-Funktion ohne Lautsprecher auszuprobieren
python3 tools/audiotag_try.py clip.aac   # was sagt AudioTag zu dieser Datei? (braucht deinen Schlüssel)
```

Der simulierte Haushalt beantwortet die Lautsprechersuche und die UPnP-Aufrufe und öffnet den
Stream, wie es ein Lautsprecher täte. Starte ihn auf einem Rechner im selben Netzwerk wie das
Gerät.

## FAQ

**Kann ich Vinyl auf Sonos hören, ohne Sonos Port, Amp oder Five?**
Dafür ist dieses Projekt da. Sonos spielt den Stream wie einen Internetradiosender. Wähle in
der Weboberfläche deinen Lautsprecher, und er startet, sobald eine Platte läuft, siehe
[Für Sonos-Nutzer](#für-sonos-nutzer). In der Sonos-App ist nichts einzurichten.

**Welche Player funktionieren?**
Alles, was einen AAC-Radiostream (ADTS) über HTTP abspielt, sollte funktionieren: Sonos, VLC,
Mediaplayer in Home Assistant, die meisten Internetradios. Bis zu 4 Player können gleichzeitig
hören.

**Wie groß ist die Verzögerung?**
Das meiste kommt vom Player: Player puffern Radiostreams, rechne auf Sonos also mit ein paar
Sekunden. Zum Plattenhören ist das in Ordnung, für Fernsehton nicht.

**Brauche ich einen Phono-Vorverstärker?**
Ja, außer dein Plattenspieler hat einen eingebaut. Die Eingänge des PCM1808 erwarten
Line-Pegel.

**Funktioniert es über WLAN?**
Nein. Der ESP32-P4 hat kein Funkmodul, und gerade das kabelgebundene Ethernet hält den Stream
frei von Aussetzern. Die Player können natürlich im WLAN hängen.

**Brauche ich zwei ADC-Module?**
Nein. Eines reicht für einen Plattenspieler, und darauf ist ein neues Gerät eingestellt. Der
zweite ADC ist für eine zweite Quelle. Siehe [Ein Eingang oder zwei](#ein-eingang-oder-zwei).

**Kann ich den zweiten Eingang später nachrüsten?**
Ja. Löte ADC B und seine Drähte auf dieselbe Platine, schalte auf der Seite Inputs *Second
input* ein und drucke die Box mit vier Cinch-Löchern (oder bohre zwei dazu).

**Wofür ist der zweite Eingang gut?**
Für eine zweite Quelle auf demselben Stream, zum Beispiel ein Kassettendeck oder einen
CD-Player neben dem Plattenspieler. Was gerade spielt, geht auf Sendung; deine Lautsprecher
spielen also immer denselben Sender.

**Wird der Ton komprimiert?**
Ja, AAC-LC mit 128 bis 320 kbit/s (Standard 192), kodiert aus dem 24-Bit-Signal des ADC.

**Schickt das Gerät etwas ins Internet?**
Nur wenn du die [Songerkennung](#songerkennung) einschaltest. Die schickt 12 Sekunden von
jedem Titel an AudioTag und die Namen von Interpret und Album an MusicBrainz. Alles andere
bleibt in deinem Netzwerk.

## Fehlersuche

| Problem | Lösung |
|---|---|
| Keine Weboberfläche, keine IP im Log | Ethernet-Kabel / PoE-Switch prüfen. Das Log zeigt `Link up`, wenn der PHY verbunden ist. |
| Klang ist dumpf, kaum Höhen | Das CJMCU-1808 hat einen Tiefpass an seinen Eingängen: [auf jedem Modul zwei Kondensatoren auslöten](#vor-dem-löten-zwei-kondensatoren-von-jedem-adc-modul-entfernen). |
| Eingang stumm (Pegel −120 dB) | Verdrahtung von MCLK/BCK/LRC prüfen und ob FMT/MD0/MD1 auf Low liegen. An GPIO3 sollten ~11,3 MHz messbar sein. |
| Der zweite Eingang taucht nicht auf | Auf der Seite Inputs *Second input* einschalten. Ein neues Gerät startet mit einem Eingang. |
| (Zwei Eingänge) Eingang A funktioniert, Eingang B ist stumm | Der zweite I2S-Controller liest seine Takte von denselben Pins. Auf manchen Boards funktioniert dieser interne Loopback womöglich nicht: `PIN_I2S_B_BCLK` / `PIN_I2S_B_WS` in `main/config.h` auf zwei freie GPIOs setzen (z. B. 15 und 16) und sie mit Drahtbrücken an GPIO14 / GPIO4 legen. |
| Brummen oder Rauschen | Die 5-V-Versorgung der ADCs filtern (siehe Verdrahtung), die Masse des Plattenspielers am Vorverstärker lassen, abgeschirmte Kabel verwenden. |
| Clipping leuchtet | Eingangs-Trim oder Ausgangspegel senken oder Auto-Headroom einschalten. |
| Musik wird nicht erkannt, oder der Lautsprecher stoppt zwischen den Titeln | Die Signalschwelle auf der Seite Inputs senken oder die Ausschaltverzögerung erhöhen. |
| (Zwei Eingänge) Die Quelle springt hin und her | Die Schwelle des rauschenden Eingangs anheben oder die Ausschaltverzögerung erhöhen. |
| Songerkennung: „API key missing" | Den AudioTag-Schlüssel auf der Seite Connect eintragen. |
| Songerkennung: „AudioTag is not reachable" | Das Gerät braucht Internetzugang und einen DNS-Server. Bei statischer IP Gateway und DNS auf der Seite Connect prüfen. |
| Songerkennung: ein Fehler, der mit „AudioTag:" beginnt | Das ist die Antwort von AudioTag, zum Beispiel ein falscher Schlüssel oder ein aufgebrauchtes Kontingent. Das Konto bei user.audiotag.info prüfen. Das Gerät wartet danach eine Stunde, bevor es wieder fragt; ein neuer Schlüssel oder der runde Pfeil auf der Seite Live beenden das Warten. |
| Songs werden doppelt erkannt, oder die falsche Stelle zählt als neuer Titel | Die Pause zwischen den Titeln ist ein Abfall um 25 dB unter die Musik für eine Sekunde. Eine sehr leise Stelle sieht genauso aus; und eine Platte, deren Pausen laut knistern, zählt als ein einziger Titel. `SONG_GAP_DROP_DB` in `main/config.h` legt den Abfall fest. |
| Die Sonos-Suche findet nichts | Die Lautsprecher müssen im selben Netzwerk sein wie das Gerät. Über VLAN-Grenzen hinweg die IP-Adresse des Lautsprechers von Hand eintragen (Seite Connect). |
| Sonos: „Speaker not reachable" | Der Lautsprecher ist aus oder hat eine neue Adresse und antwortet nicht auf die Suche. *Search* drücken und ihn neu auswählen. |
| Sonos: „Speaker cannot open the stream" | Der Lautsprecher erreicht das Gerät nicht auf Port 8000 (Firewall, VLAN), oder es hören bereits 4 Player. |
| Home Assistant zeigt kein Gerät | Den MQTT-Zustand auf der Seite Connect prüfen. Der Discovery-Präfix muss zu HA passen (Standard `homeassistant`). |
| Oberfläche nach einer Netzwerkänderung nicht erreichbar | Die neue statische IP verwenden. Ist sie unbekannt oder falsch, die Einstellungen mit `idf.py erase-flash` löschen und neu flashen; das Gerät startet mit DHCP. |

## Projektaufbau

```
main/
  config.h          Pins, EQ-Struktur, Standardwerte, Ports (Build-Zeit)
  app_config.h      prüft config.h, abgeleitete Konstanten
  main.c            Startreihenfolge, OTA-Rollback-Prüfung
  settings.c        Laufzeiteinstellungen: Feldtabelle, NVS-Speicher, Änderungs-Listener
  audio.c           doppelte I2S-Aufnahme, Verarbeitungskette, AAC-Kodierung
  mixer.c           Trim, Pegelmessung, Signalerkennung, Quellenwahl, Überblenden
  dsp.c             Rumpelfilter, Equalizer, Pegel
  dsp_filters.h     Biquad-Filterentwurf (RBJ Audio EQ Cookbook)
  stream_server.c   HTTP-Audiostream, ein Sende-Task je Hörer
  web_server.c      Weboberfläche, JSON-API, OTA
  mqtt_ha.c         MQTT und Home-Assistant-Discovery
  sonos.c           Sonos: Lautsprechersuche, Auto-Play und Auto-Stop (UPnP)
  sonos_xml.c       das bisschen XML dafür, ohne ESP-IDF-Abhängigkeiten
  songrec.c         Songerkennung: Ausschnitt, AudioTag, Cover-Suche
  song_parse.c      Antworten auswerten und Stream-Titel, ohne ESP-IDF-Abhängigkeiten
  network.c         Ethernet, statische IP, mDNS
  www/              gebaute Weboberfläche (erzeugt von tools/build_web.sh)
web/                Quellen der Weboberfläche (HTML, JS, Tailwind CSS)
tools/
  build_web.sh      baut web/ nach main/www/
  mock_ui.py        Weboberfläche mit simuliertem Gerät
  mock_sonos.py     simulierter Sonos-Haushalt
test/               Host-Tests (test/run.sh)
hardware/
  perfboard.py      Platinenzeichnung (docs/perfboard.svg)
  enclosure.py      Gehäuse für den 3D-Drucker (hardware/stl/*.stl)
  layout.py         Platinengeometrie, von beiden genutzt
partitions.csv      zwei OTA-App-Slots mit je 4 MB
.github/workflows/  CI: Firmware-Build, Host-Tests und Prüfung der Web-Dateien
```

## Lizenz

Dieses Projekt steht unter der [MIT-Lizenz](LICENSE). Es darf völlig frei genutzt, verändert,
angepasst und weitergegeben werden, privat wie kommerziell. Einzige Bedingung: Der Lizenzhinweis
bleibt enthalten.

## Mitmachen

Beiträge, Forks und Verbesserungen sind sehr willkommen: Eröffne ein Issue oder einen Pull
Request. Besonders hilfreich sind Bauberichte (welches PCM1808-Modul, welche Lochrasterplatine,
welche Player). Wenn dir Rumble Jungle nützt, hilft ein ⭐ auf GitHub anderen, es zu finden.
