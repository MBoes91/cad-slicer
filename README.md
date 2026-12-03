# FormWerk

Parametrisches 3D-CAD für den 3D-Druck, in der Bedienung an Autodesk Inventor angelehnt,
mit integriertem Slicer für den **Creality Ender 3 V2** (220 × 220 × 250 mm, 0,4-mm-Düse, Marlin).

Technik: C++17, Qt 6 (Oberfläche), OpenCascade (CAD-Kernel), Clipper (2D-Polygone im Slicer).

![Modell](docs/modell.png)
![Skizze](docs/skizze.png)
![Muster und Bohrung](docs/muster-bohrung.png)
![Wandung](docs/wandung.png)
![Druckvorschau](docs/druckvorschau.png)

## Stand (Version 0.1)

**Allgemein**
- Datei-Menü: Neu, Öffnen, Zuletzt geöffnet, Speichern (unter) im eigenen Format `.fwpart`
- Rückgängig/Wiederholen (Strg+Z / Strg+Y) für alle Modelländerungen
- Slicen im Hintergrund mit Fortschrittsanzeige und Abbrechen

**Modellieren**
- Multifunktionsleiste mit den Registern *3D-Modell*, *Ansicht* und *3D-Druck*
- Modellbrowser mit Feature-Baum: Doppelklick bearbeitet, Rechtsklick bietet Unterdrücken und Löschen
- **Skizzenmodus**: Linie (Linienzug), Rechteck, Kreis, Bogen mit der Maus zeichnen, Fangen an vorhandenen Punkten,
  automatische Horizontal-/Vertikal-Abhängigkeiten, Punkte ziehen, Konstruktionsgeometrie
- **Abhängigkeiten**: koinzident, horizontal, vertikal, parallel, senkrecht, tangential, gleich, fixiert, Mittelpunkt, Punkt auf Objekt
- **Bemaßungen**: Länge, Abstand (horizontal/vertikal/ausgerichtet), Durchmesser, Radius, Winkel; Doppelklick ändert den Wert,
  getriebene Bemaßungen bei Überbestimmung, Anzeige der offenen Freiheitsgrade („Vollständig bestimmt")
- Extrusion (Verbinden, Differenz, Schnittmenge, symmetrisch), Drehung um eine Skizzenachse
- Bohrung an Skizzenpunkten (neues Skizzenwerkzeug *Punkt*, sonst Kreismitten): einfach, Senkung, Kegelsenkung, Tiefe oder durch alle, Bohrspitze 118°
- Rundung und Fase: Kanten im 3D-Fenster anklicken (erneuter Klick entfernt sie), Radius/Abstand mit Live-Vorschau
- Wandung: Körper aushöhlen (innen/außen), Flächen anklicken, die offen bleiben; ohne Auswahl geschlossener Hohlkörper
- Skizzenwerkzeuge Polygon (beliebige Eckenzahl), Langloch (Mitte zu Mitte) und Rundung an Ecken (tangential, Radius bemaßt)
- Import von STEP- und STL-Dateien (Datei ▸ Öffnen oder Verwalten ▸ Importieren), z. B. um heruntergeladene Modelle zu slicen; Export als STEP und STL
- Rechteckige und runde Anordnung von Extrusionen, Drehungen und Bohrungen; Spiegeln von Features oder des ganzen Körpers an XY/XZ/YZ
- Datei als Programmargument öffnen (z. B. Doppelklick auf `.fwpart` unter Windows)
- Parametrische Neuberechnung: Maß ändern, Modell baut sich neu auf
- Dynamische Eingabe beim Skizzieren: Werte (X/Y, Länge/Winkel, Breite/Höhe, Durchmesser) direkt am Mauszeiger tippen, Tab wechselt das Feld, Enter setzt den Punkt und legt die Bemaßung an (auch mit Gleichungen wie "d0 / 2")
- Parameter (fx): jede Bemaßung und jeder Feature-Wert ist ein Parameter (d0, d1 …), Gleichungen wie "d0 * 2" oder "Breite / 2" in der Parametertabelle, in Bemaßungen und in der Eigenschaften-Palette, Benutzerparameter, Bemaßungen mit Gleichung zeigen "fx:"
- Varianten (Verwalten › Varianten, wie iParts): Tabelle mit einer Zeile je Variante (z. B. S, M, L) – Spalten sind Parameter (Zahl oder Gleichung) oder Features (berechnet/unterdrückt); Doppelklick im Modellbrowser schaltet um, „Alle exportieren“ speichert jede Variante als STL oder STEP
- Zeichnung (Verwalten › Zeichnung oder Datei › Exportieren › Zeichnung): Normblatt A4/A3 quer nach DIN mit Vorderansicht, Draufsicht und Seitenansicht in Erstwinkelprojektion plus Isometrie, verdeckte Kanten gestrichelt, Mittellinien, automatische Bemaßung (Gesamtmaße, Durchmesser mit Anzahl, Lage der Bohrungen), Schriftfeld mit Benennung, Nummer, Werkstoff, Masse, Maßstab (automatisch oder fest) – als PDF speichern
- Baugruppen (Startseite › Baugruppe oder Datei › Neue Baugruppe, Dateiformat .fwasm): Bauteile platzieren, das erste ist fixiert; Abhängigkeiten Passend (Flächen gegeneinander oder Achsen fluchtend), Fluchtend und Einfügen (Bolzen in Bohrung) mit Abstand und Richtungsumkehr; Löser auch für mehrere Bolzen und Ketten; freie Bauteile mit der Maus ziehen oder um Werte verschieben/drehen; Kollisionsprüfung (rot markiert, mit Volumen); Doppelklick öffnet das Bauteil, gespeicherte Bauteile werden in offenen Baugruppen nachgeladen; Export der ganzen Baugruppe als STEP oder STL
- Explosionsansicht (Baugruppe › Explosion, Taste E): automatisch entlang der Abhängigkeiten, radial oder nur in Z/X/Y; Bauteile von Hand nachziehen, Animation, Zeichnung als PDF, STEP-Export
- Gelenke (Baugruppe › Bewegen): Abhängigkeit schieben (Abstand) oder drehen (um die Einfügeachse) zwischen zwei Grenzen, Animation mit Kollisionsprüfung, Bewegungsbereich speicherbar
- Baugruppe drucken (Baugruppe › Drucken): Bauteile mit Anzahl wählen (Normteile standardmäßig weggelassen), jedes Teil automatisch auf die größte ebene Fläche gelegt und auf möglichst wenige Betten verteilt; mehrere importierte Körper in einem Bauteil werden ebenso als einzelne Druckteile behandelt
- Normteile (Baugruppe › Normteil, Taste N): Zylinder-, Sechskant- und Senkschrauben, Muttern, Scheiben, Einschmelzmuttern, Magnete und Kugellager nach ISO/DIN-Tabellen (offline eingebaut), dazu ein Ordner für eigene Teile (STEP, STL, FormWerk); Stückliste mit CSV-Export. Bohrung mit Vorlagen für Einschmelzmuttern, Durchgangsbohrungen, Senkungen, Muttertaschen (Sechskant) und Magnete
- Blech (Register Blech): Fläche in Blechdicke, Laschen an geraden Kanten mit Länge, Winkel, Innenradius und K-Faktor; Abwicklung mit Zuschnittmaß und Biegelinien, Export als DXF oder STEP
- Schnittansicht (Ansicht › Schnittansicht): Modell an einer Ebene quer zu X, Y oder Z aufschneiden, Schnittfläche schraffiert
- Rückgängig-Verlauf (Verwalten › Verlauf oder Pfeil am Rückgängig-Knopf): alle Schritte mit Beschreibung, Sprung zu jedem früheren Stand
- Bauteilende im Browser ziehen oder per Rechtsklick verschieben, Skizzen ein-/ausblenden, Features umbenennen (langsamer Doppelklick oder F2 im Browser)
- Markierungsmenü per Rechtsklick (im Modell und in der Skizze), auch als Geste: rechte Taste halten, in Richtung ziehen, loslassen
- 2D-Skizze wie in Inventor: Ursprungsebene oder ebene Bauteilfläche im 3D-Fenster anklicken; Bauteilkanten erscheinen als Bezug in der Skizze; Rechtsklick auf eine Ursprungsebene im Browser → Neue Skizze
- Eigenschaften-Palette für Extrusion und Drehung mit Live-Vorschau, Ziehpfeil für den Abstand, Enter = OK, Esc = Abbrechen
- Bedienrahmen wie Inventor: Schnellzugriff-Leiste, Register 3D-Modell/Prüfen/Verwalten/Ansicht/Umgebungen, kontextuelle Register Skizze und 3D-Druck, Startseite mit "Zuletzt verwendet", Dokument-Register unten, Navigationsleiste rechts, Bauteilende im Browser
- ViewCube, Ausgangsansicht (F6), vorherige Ansicht (F5), Standardansichten, Darstellung schattiert/mit Kanten/Drahtkörper, Perspektive, physikalische Eigenschaften, STL-Export

**Slicer (Ender 3 V2)**
- Wände, Boden- und Deckschichten, Linien-Infill (abwechselnd ±45°), Skirt
- Rückzug (Bowden, 5 mm), Lüfter ab Schicht 2, Start-/End-G-Code mit Reinigungslinie
- Alle Einstellungen in Gruppen (Qualität, Wände, Deck/Boden, Füllung, Geschwindigkeit, Temperatur,
  Kühlung, Rückzug, Haftung, Material, Maschine inkl. Start-/End-G-Code), mit einfacher und Experten-Ansicht
- Druckprofile: 4 mitgelieferte (PLA Standard/Fein/Schnell, PETG), eigene speichern, importieren, exportieren (`.fwprofile`)
- Höhen-Ereignisse: Pause (Kopf parken, M0), Filamentwechsel (M600), Düsen-/Betttemperatur, Lüfter,
  Geschwindigkeit, Fluss oder eigener G-Code ab einer Höhe; direkt aus der Schichtvorschau einfügbar
- Automatische Stützen (überall oder nur vom Druckbett) mit Überhangwinkel, Dichte und Abständen
- Baumstützen (Druckeinstellungen › Stützen › Stützenart: Baum): dünne Äste unter Überhängen, die nach unten zu Stämmen zusammenwachsen und dem Teil ausweichen; Astwinkel, Astspitze und Stammdurchmesser einstellbar
- Vasenmodus (Druckeinstellungen › Wände): nach den Bodenschichten nur die Außenwand als durchgehende Spirale, Z steigt stetig – keine Naht
- Bild-Relief / Lithophane (Verwalten › Einfügen): aus einem Foto eine Platte, die im Gegenlicht das Bild zeigt, oder ein Relief; Dicke, Rahmen, Raster und Biegung (z. B. Lampenschirm) einstellbar
- Automatisch sichern (Datei › Automatisch sichern …): nicht gespeicherte Änderungen werden alle paar Minuten in einen Wiederherstellungsordner gesichert; nach Absturz oder Stromausfall bietet FormWerk beim Start an, sie wiederherzustellen
- Zahnrad- und Federgenerator (Register Konstruktion): Stirnräder mit Evolventenverzahnung (gerade, schräg, Pfeil), Zahnradpaar mit Achsabstand, Zahnstange, D-Bohrung für Motorwellen, Nabe; Druckfedern (rund oder rechteckig, plane Enden, Endringe) und Spiralfedern
- Schraubverbindungs-Assistent (Konstruktion › Schraubverbindung): an Skizzenpunkten Durchgangsbohrung mit Kopfsenkung und Muttertasche auf der Austrittsseite, Einschmelzmutter oder Kernloch; misst die Materialstärke, wählt die Normschraubenlänge und erstellt die Stückliste
- Zeichnungen: Seitenansicht als Schnitt A–A (schraffiert, Schnittverlauf in der Vorderansicht), vollständige Bemaßung mit Kettenmaßen, Baugruppenzeichnung mit Positionsnummern und Stückliste über dem Schriftfeld
- Druck-Warteschlange (3D-Druck › Warteschlange): Aufträge sammeln, ordnen und nacheinander am Drucker starten (nie automatisch, erst Bett abräumen); Druckstatistik mit Druckzeit, Filament, Kosten, Erfolgsquote, Monatsdiagramm und CSV-Export
- Vorschaubilder: beim Speichern wird ein isometrisches Bild in die .fwpart/.fwasm geschrieben; es erscheint auf der Startseite und – nach Installation mit dem Setup – als Miniatur im Windows-Explorer
- Automatische Updates: FormWerk prüft beim Start (höchstens einmal täglich) die neueste GitHub-Version, zeigt die Neuerungen und installiert das Setup auf Wunsch (SHA-256 geprüft); Datei › Nach Updates suchen. Neue Versionen entstehen über Actions › Windows-Build › Run workflow mit „veröffentlichen“ (oder einen Tag wie v0.2.0)
- Fotorealistisches Rendern (Ansicht › Rendern): Pfadverfolgung mit Materialien (PLA matt/glänzend, PETG, Seiden-PLA, Aluminium, Stahl, Messing, Gold), Studio- oder Werkbank-Umgebung, Boden mit weichem Schatten; die Vorschau wird laufend feiner, das Bild wird bis 2560 × 1440 als PNG gespeichert
- Belastungsanalyse (Prüfen › Belastung (FEM)): Flächen festhalten und belasten, Vergleichsspannung farbig, Verformung überhöht, Sicherheitsfaktor je Material (PLA, PETG, ABS, ASA, PA, PC, TPU, Aluminium, Stahl); Voxel-Hexaeder mit inkompatiblen Moden, am Kragbalken auf 0,2 % genau
- Linear/Pressure Advance (Druckeinstellungen › Rückzug): Marlin M900 K oder Klipper SET_PRESSURE_ADVANCE, auch als Höhen-Ereignis; Kalibrierturm unter Prüfen › Kalibrieren › Linear Advance
- Kostenrechnung (3D-Druck › Kosten): Filament, Strom (Leistung × Strompreis), Verschleiß je Stunde und Aufschlag, Summe und Preis je Teil; Werte im Druckprofil speicherbar
- 3MF: öffnen und importieren (auch mehrere Objekte, Farben, Teilmodelle wie bei Bambu/Orca) und exportieren (Datei › Exportieren oder G-Code-Menü) samt Farben und Druckprofil; Einstellungen aus PrusaSlicer- und Orca/Bambu-Projekten werden auf Wunsch übernommen
- Druckermonitor (3D-Druck › Druckermonitor): Kamerabild, Fortschritt, Schicht, Z, Restzeit und Temperaturverlauf von OctoPrint oder Klipper/Moonraker; Druck anhalten, fortsetzen oder abbrechen; Kamera wird automatisch gefunden oder in der Druckerverbindung eingetragen
- 3Dconnexion SpaceMouse (Windows, ohne Treiber-SDK): Modell folgt der Kappe, Horizont halten, nur stärkste Achse, Empfindlichkeit und Achsen umkehren unter Ansicht › SpaceMouse; Tasten für Startansicht und Einpassen
- Brücken erkennen: Flächen über Luft werden in einem Zug von Auflage zu Auflage gedruckt (Richtung automatisch, eigene Geschwindigkeit, Lüfter und Fluss), in der Vorschau blau
- Überhänge: Wandabschnitte, die steiler als der eingestellte Winkel (Standard 45°) überstehen, werden langsamer und mit voller Kühlung gedruckt, in der Vorschau gelb
- Glätten (Ironing): Oberseiten werden mit der heißen Düse und wenig Material (Standard 12 %) in 0,1-mm-Bahnen nachgefahren, wahlweise alle Oberseiten oder nur die oberste Fläche
- Variable Schichthöhe: dünne Schichten an flachen Schrägen und Rundungen, dicke an senkrechten Wänden (0,08 bis 0,28 mm, erlaubte Stufung einstellbar); die Schichtvorschau zeigt die Höhe jeder Schicht
- Fahrwege im Teil (Combing): Leerfahrten bleiben innerhalb des Teils und umfahren Löcher, innen ohne Rückzug (bis 30 mm, einstellbar); die Vorschau zeigt die Leerfahrten der aktuellen Schicht (hellblau im Teil, dunkelblau mit Rückzug)
- Mindestschichtzeit (Standard 8 s): kleine Schichten werden gleichmäßig langsamer gedruckt (nie unter 10 mm/s), damit sie abkühlen; nach dem Slicen steht in der Statuszeile, wie viele Schichten betroffen sind
- Farbwechsel bei Höhe: in der Schichtvorschau die Schicht wählen, „Farbwechsel“ klicken und die neue Filamentfarbe aussuchen; der Drucker hält dort mit M600 an. „Filamentfarben“ zeigt die Vorschau in den echten Farben, die Statuszeile den Verbrauch je Farbe
- Druck-Modifikatoren (Quader/Zylinder, im Bauteil gespeichert): Infill-Zonen mit eigener Dichte, Stützen erzwingen, Stützen sperren
- Zu große Bauteile für den Druck teilen (3D-Druck › Teilen): Schnitte automatisch nach Bauraum oder von Hand, Verbindung mit Passstiften (auch als Druckteil), Zapfen, Schwalbenschwanz oder Schraube mit Mutterfalle; Explosionsansicht, jedes Teil einzeln slicen oder alle Teile auf einmal als G-Code speichern
- Mehrere Teile auf einem Bett: Die geteilten Teile (samt Passstiften) werden automatisch angeordnet, bei Bedarf um 90° gedreht und auf möglichst wenige Betten verteilt. In der Teileauswahl "Alle auf einem Bett" bzw. "Bett 1 von 2" wählen und wie gewohnt slicen; "Alle Teile speichern" fragt, ob nach Betten oder einzeln gespeichert wird
- Lage auf dem Druckbett je Druckteil (3D-Druck › Ausrichten): um X/Y/Z drehen (±90° oder Wert), Fläche anklicken und aufs Bett legen, größte Fläche automatisch nach unten, Teil im Grafikfenster verschieben; wird in der Bauteildatei gespeichert und beim Slicen und "Alle Teile speichern" verwendet
- Gewinde (3D-Modell › Ändern › Gewinde): echtes, druckbares Gewinde auf Bolzen oder in Bohrungen – metrisch (M2–M48), Rohrgewinde G, Trapez Tr, Rund Rd; Größe automatisch nach Durchmesser, Rechts/Links, Länge/Versatz, Spiel je Seite, Fasen an freien Enden; Ausführung Normprofil, druckoptimiert (45°-Flanken) oder nur Kernloch/Bolzen zum Schneiden
- Passung (3D-Modell › Ändern › Passung, auch direkt in der Bohrung): Bohrungen und Bolzen anklicken, Art wählen – fest, gleitend, lose oder eigenes Spiel – und FormWerk macht Bohrungen größer bzw. Bolzen kleiner; die Werte stimmt der Passungstest im Kalibrier-Assistenten auf den eigenen Drucker ab
- Arbeitselemente (3D-Modell › Arbeitselemente): Arbeitsebenen (Versatz von Ebene/Fläche, Winkel um Achse oder Kante, Mittelebene) und Arbeitsachsen (durch Zylinder, Kante oder als Schnitt zweier Ebenen); Skizzen auf Arbeitsebenen folgen deren Lage, Spiegeln an Arbeitsebenen, runde Muster um Arbeitsachsen
- Skizzenwerkzeuge: Spline (offen/geschlossen), Ellipse (unter Kreis), Stutzen (X), Dehnen, Versatz (O, ganze Kontur, Seite per Maus), Spiegeln an einer Linie, rechteckiges und rundes Muster; Mehrfachauswahl mit Strg+Klick oder Rahmen
- Text und Prägen: Skizzentext (T) mit Schrift, Versalhöhe, Drehung, fett/kursiv und Ausrichtung; „Prägen“ setzt ihn erhaben auf, graviert ihn vertieft oder beides ab der Skizzenebene (Richtung automatisch). Text innerhalb einer Kontur wird beim Extrudieren ausgespart (Schablone)
- Sweeping (Profil entlang eines Pfades aus einer zweiten Skizze, Ausrichtung „Pfad folgen“ oder „parallel“) und Erhebung (Übergang durch mehrere Querschnitte, glatt oder gerade, auch als geschlossener Ring)
- Rippe (offene Skizzenlinie mit Dicke bis zum Körper, parallel oder senkrecht zur Skizzenebene) und Flächenverjüngung (Seitenflächen um einen Winkel gegen die Zugrichtung neigen, feste Ebene wählbar)
- Messen (Prüfen › Messen, M): Fläche, Kante oder Punkt anklicken; die zweite Auswahl zeigt Abstand, dX/dY/dZ und Winkel. Physikalische Eigenschaften mit Werkstoff (wird im Bauteil gespeichert), Volumen, Oberfläche, Masse, Schwerpunkt, Filamentbedarf und Kosten
- Druckgerecht prüfen (Prüfen › Druckgerecht prüfen): färbt das Modell in der Drucklage ein – Überhänge orange, zu dünne Wände rot, knappe gelb, zu kleine Löcher lila, Auflage blau – mit Flächen, dünnster Stelle und Tipps; Grenzwerte einstellbar
- Kalibrier-Assistent (Prüfen › Kalibrieren): Temperaturturm mit eingeprägten Temperaturen, Brücke und Überhang; Rückzugstest mit steigender Rückzugslänge (neues Höhen-Ereignis „Rückzugslänge“); Flusstest-Würfel; E-Schritte-Test. Jeweils G-Code speichern oder in der Vorschau ansehen und das Ergebnis mit einem Klick ins Profil übernehmen
- Maßgenauigkeit (Druckeinstellungen › Maßgenauigkeit): Elefantenfuß-Ausgleich (erste Schicht 0,2 mm nach innen), Löcher bis 30 mm Ø im Radius 0,1 mm größer, Außenmaße anpassen; Überhang-, Stützen- und Deckschicht-Erkennung rechnen weiter mit den echten Konturen
- Maßstab je Achse (Prüfen › Kalibrieren › Maßstab): gedrucktes Teil nachmessen (oder das Maßstab-Kreuz 80 × 80 × 20 mm drucken), Soll-Maße vom Bauteil übernehmen, echte Maße eintragen – FormWerk rechnet den Faktor für X, Y und Z aus und wendet ihn beim Slicen auf alle Teile an
- Skizze: Erstellungsarten wie in Inventor (Rechteck zwei/drei Punkte und vom Mittelpunkt, Kreis tangential, Bogen drei Punkte/tangential, Polygon ein-/umschrieben), Bemaßung hängt an der Maus, Profilbereiche bei verzweigten Skizzen anklickbar
- Brim, Füllmuster Linien, Gitter, Gyroid, Wabe und Kubisch (auch in Infill-Zonen), Z-Naht: kürzester Weg, hinten, in Ecken, zufällig oder zum Punkt, eigene Temperaturen für die erste Schicht
- Fuzzy Skin (Druckeinstellungen › Wände): die Außenwand zittert zufällig um ±0,15 mm für eine raue, griffige Oberfläche; Löcher und erste Schicht bleiben glatt
- Dünne Wände (Druckeinstellungen › Wände): Stellen schmaler als zwei Linien – feine Rippen, kleine Schrift, spitze Keile – werden als eine Mittellinie mit genau passender Breite gedruckt statt doppelt oder gar nicht (in der Vorschau rosa)
- Direkt drucken (Pfeil neben „G-Code speichern“): auf SD-Karte/USB-Stick schreiben (Laufwerk wird erkannt) oder per Netzwerk an OctoPrint bzw. Klipper (Moonraker) schicken und sofort drucken; der Fortschritt steht unten rechts in der Statusleiste
- Schätzung von Druckzeit, Filamentlänge, Gewicht und Kosten
- Farbige Schichtvorschau auf dem Druckbett, Druckzeit- und Filamentschätzung
- G-Code mit `;LAYER:` / `;TYPE:`-Kommentaren (kompatibel mit gängigen G-Code-Viewern)

**Tastenkürzel:** Strg+N/O/S Datei · Strg+Z/Y Rückgängig/Wiederholen · S Skizze (darin: L Linie, R Rechteck, C Kreis, A Bogen, D Bemaßung, Esc Auswählen) · E Extrusion · R Drehung · H Bohrung · F Rundung · Strg+Umschalt+K Fase · Strg+Umschalt+R/O rechteckige/runde Anordnung · Strg+Umschalt+M Spiegeln · F2/F3/F4 halten + linke Maustaste: Pan/Zoom/Orbit · F5 vorherige Ansicht · F6 Ausgangsansicht · Pos1 Alles zoomen · Strg+R Slicen · Strg+G G-Code speichern

**Maus:** Rad = Zoom · Mittlere Taste = Verschieben · Umschalt+Mitte = Orbit · Doppelklick Mitte = Alles zoomen · Rechtsklick = Kontextmenü

## Nächste Schritte

1. Arbeitsebenen und -achsen, Muster entlang beliebiger Kanten
2. STEP-Import/-Export, STL-Import
3. Slicer: Baumstützen, Brücken-Erkennung, Combing

## Programm unter Windows 10 holen

Ohne selbst zu kompilieren: Auf GitHub unter **Actions → Windows-Build** den letzten erfolgreichen
Lauf öffnen. Dort gibt es zwei Artefakte:

- **FormWerk-Setup**: entpacken, `FormWerk-Setup-x.y.z.exe` ausführen. Installiert nach
  `C:\Program Files\FormWerk`, legt Startmenü- und auf Wunsch Desktop-Verknüpfung an, öffnet
  `.fwpart`/`.fwasm` per Doppelklick und lässt sich unter *Einstellungen › Apps* deinstallieren.
  Ein Update installiert man einfach über die alte Version.
- **FormWerk-Windows**: portable Version zum Entpacken, `formwerk.exe` starten.

Windows SmartScreen kann warnen, weil das Programm nicht signiert ist: „Weitere Informationen“ → „Trotzdem ausführen“.
Der allererste Lauf dauert lange (Qt und OpenCascade werden einmalig gebaut), danach geht es schnell.

## Selbst bauen unter Windows 10

1. [Visual Studio 2022 Community](https://visualstudio.microsoft.com/de/) mit der Workload „Desktopentwicklung mit C++" installieren
2. vcpkg einrichten (einmalig):
   ```powershell
   git clone https://github.com/microsoft/vcpkg C:\vcpkg
   C:\vcpkg\bootstrap-vcpkg.bat
   ```
3. Bauen (in der „Developer PowerShell for VS 2022"):
   ```powershell
   cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=C:\vcpkg\scripts\buildsystems\vcpkg.cmake
   cmake --build build --config Release
   build\Release\formwerk.exe
   ```
   vcpkg lädt und baut Qt, OpenCascade und Clipper automatisch (`vcpkg.json`). Das erste Mal dauert das 1–2 Stunden.

## Bauen unter Linux (Ubuntu/Debian)

```bash
sudo apt install cmake g++ qt6-base-dev libgl-dev libtbb-dev libpolyclipping-dev \
  libocct-modeling-algorithms-dev libocct-modeling-data-dev libocct-visualization-dev \
  libocct-data-exchange-dev libocct-foundation-dev
cmake -S . -B build && cmake --build build -j
./build/formwerk_tests && ./build/formwerk
```

## Aufbau

```
src/core/     Skizzen, Features (Extrusion, Drehung), Bauteil mit Neuberechnung
src/slicer/   Triangulierung, Schichtkonturen, Wände/Infill (Clipper), Marlin-G-Code
src/app/      Qt-Oberfläche: Multifunktionsleiste, Modellbrowser, OpenCascade-3D-Ansicht
tests/        Tests für Modellierung und Slicer
```
