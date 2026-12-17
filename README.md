# OpenSimWheel Suite v1.9.0 — PC, Console, FFB Control & Dash Studio (C++20)

Router telemetrico multipiattaforma ad alte prestazioni (**100Hz core / 40Hz Wi-Fi UDP**) scritto in **C++20** con **25 unit test automatici**, server web integrato e interfaccia grafica nativa **Dear ImGui** in **5 lingue (`IT / EN / DE / FR / ES`)**.

## Installazione Rapida su Qualsiasi Linux

Compatibile con le principali distribuzioni Linux x86_64 (incluse **SteamOS / Steam Deck**, **Bazzite**, Ubuntu, Fedora, Arch e openSUSE):

### Metodo 1: AppImage Portabile (Zero installazione, ideale per SteamOS / Bazzite)
1. Scarica il file `.AppImage` dalla sezione **Releases**.
2. Rendilo eseguibile e avvialo con un click o da terminale:
```bash
chmod +x OpenSimWheel-Hub-*-Linux-x86_64.AppImage
./OpenSimWheel-Hub-*-Linux-x86_64.AppImage
```

### Metodo 2: Installer Universale `.run` (Installazione guidata nel sistema)
1. Scarica il file `.run` dalla sezione **Releases**.
2. Avvia l'installer automatico:
```bash
chmod +x OpenSimWheel-Hub-*-Linux-x86_64.run
./OpenSimWheel-Hub-*-Linux-x86_64.run
```

### Metodo 3: Archivio Precompilato `.tar.gz`
1. Scarica e decomprimi l'archivio `.tar.gz` dalla sezione **Releases**.
2. Entra nella cartella estratta ed esegui `./install.sh`.

### Metodo 4: Compilazione da Sorgente
1. Clona il repository dal tuo profilo GitHub ed entra nella cartella del progetto.
2. Esegui `./install.sh` per installare le dipendenze e compilare il codice.

## Moduli Integrati nella OpenSimWheel Suite v1.9.0
- **Pit-Wall Telemetry Hub (`osw_hub_gui`):** Auto-Sniffer 100Hz per 7 simulatori PC (ACC, AC, LMU, rF2, ACE, RRRE, PMR) + ponte `/dev/shm` Proton + sblocco temporaneo Kernel (`ptrace_scope`) in RAM.
- **Console Telemetry Bridge Integrato:** Decifratura nativa **Salsa20** per **Gran Turismo 7 (PS4/PS5 UDP 33739)**, **Forza Motorsport / Horizon (Xbox UDP 5300)** e **F1 23/24/25 Console (UDP 20778)**.
- **FFB Control HUB (`osw_ffb_gui`):** Regolazione in tempo reale di Gain, Damper, Friction, Inertia, Spring, Angolo di sterzo e Calibrazione Centro hardware Direct Drive su Linux PIDFF.
- **Dash Studio (`/studio`) & Web LiveDash (`porta 8080`):** Editor visuale drag-and-drop con 42 widget, QR Code nativo C++20 e supporto volanti USB HID (PXN VD10/GT ONE, Logitech, Fanatec, Moza, Simagic).

## Caratteristiche Principali
- **Volanti USB HID Nativi (`/dev/hidraw*`):** PXN VD10 / GT ONE (`36E6:4003` con SimHub Mode e LED Blu-Rosso-Blu), Logitech, Fanatec, Moza Racing, Simagic.
- **Auto-Sniffer Simulatori (100Hz):** ACC (`9001`), AC (`9003`), LMU/rF2 (`9005`), ACE (`9007`), RRRE (`9009`), PMR (`7576`) + ponte `/dev/shm` per Steam Proton.
- **Sicurezza Kernel Temporanea (`ptrace_scope`):** sblocco in RAM solo mentre l'Hub è attivo e ripristino automatico alla chiusura.
- **Web Dashboard & QR Code Nativo (`porta 8080`):** LiveDash, GT3, Hybrid, Dash Studio (42 widget), Lap Analyzer e PitWall Timing.

---

The Story Behind This Project

Hi! I'm a sim racer in my mid-50s, and I love PC and console gaming—especially sim racing. I used to race with a Thrustmaster SF1000 wheel (which I've now retired), and on Linux, its built-in display just refused to work. On Windows, you have plenty of options that simply aren't available on Linux. Since I really wanted to see my display light up and work properly, I started searching forums for solutions. Every guide pointed to Wine and SimHub—which I love on Windows—but since it isn't native to Linux, getting it to run smoothly can give you a real headache. So, I decided to start writing a few lines of code on my own just to get the screen working. Eventually, I hit a wall—it was getting too difficult—so I dove deep into C++20 and telemetry protocols to get past that hurdle. From there, I built this release, which I want to share with you—headache-free! Today I race with a PXN VD10 wheelbase and a GT-ONE wheel. Since my SF1000 is now retired, I'm leaving this project in the hands of the community—if you have any feedback, I’d be happy to hear it.

🇮🇹 Italiano


La storia dietro questo progetto

Ciao! Sono un simracer di circa 56 anni e amo i giochi su PC e console, in particolare il simracing. Avevo un volante Thrustmaster SF1000 (che ora ho messo a riposo), e su Linux il suo display non ne voleva sapere di funzionare. Su Windows hai molte scelte che qui su Linux non hai, così, volendo vedere il mio display accendersi e funzionare come si deve, ho iniziato a cercare guide e post su come farlo andare. Tutti portavano a Wine e SimHub — che adoro su Windows, ma non essendo nativo su Linux ti fa venire il mal di testa se non funziona bene. Così ho deciso di iniziare a scrivere qualche riga di codice per conto mio per far accendere lo schermo. A un certo punto mi sono bloccato perché era troppo difficile, così mi sono immerso nel C++20 e nei protocolli telemetrici per superare lo scoglio. Da lì ho costruito questa release che voglio condividere con voi, senza mal di testa! Oggi corro con una base PXN VD10 e volante GT-ONE. Ora che il mio SF1000 è a riposo, lascio questo progetto alla community: se avete dei feedback ne sarò davvero contento.

🇩🇪 Deutsch


Die Geschichte hinter diesem Projekt

Hallo! Ich bin ein Simracer Mitte 50 und liebe PC- und Konsolenspiele – vor allem Simracing. Ich hatte ein Thrustmaster SF1000 Lenkrad (das ich inzwischen in den Ruhestand geschickt habe), aber unter Linux wollte das integrierte Display einfach nicht funktionieren. Unter Windows hat man viele Möglichkeiten, die es unter Linux schlichtweg nicht gibt. Da ich mein Display unbedingt leuchten und richtig funktionieren sehen wollte, habe ich in Foren nach Lösungen gesucht. Alle Anleitungen führten zu Wine und SimHub – auf Windows liebe ich es, aber da es nicht nativ für Linux ist, bereitet einem die Einrichtung echte Kopfschmerzen. Also beschloss ich, selbst ein paar Zeilen Code zu schreiben, um das Display zum Laufen zu bringen. Irgendwann kam ich nicht mehr weiter, weil es zu schwierig wurde, und habe mich tief in C++20 und Telemetrie-Protokolle eingearbeitet, um diese Hürde zu überwinden. Daraus ist dieses Release entstanden, das ich nun mit euch teilen möchte – ganz ohne Kopfschmerzen! Heute fahre ich mit einer PXN VD10 Wheelbase und einem GT-ONE Lenkrad. Da mein SF1000 nun im Ruhestand ist, übergebe ich dieses Projekt an die Community – über euer Feedback würde ich mich sehr freuen.

🇪🇸 Español


La historia detrás de este proyecto

¡Hola! Soy un simracer de unos 56 años y me encantan los videojuegos de PC y consola, especialmente el simracing. Tenía un volante Thrustmaster SF1000 (que ahora he jubilado), y en Linux su pantalla simplemente se negaba a funcionar. En Windows tienes muchas opciones que aquí en Linux no existen. Como tenía muchas ganas de ver mi pantalla encenderse y funcionar como es debido, empecé a buscar publicaciones sobre cómo hacerla andar. Todas las guías llevaban a Wine y SimHub —que me encanta en Windows, pero al no ser nativo en Linux, te da dolor de cabeza si no va fino—. Así que decidí empezar a escribir algunas líneas de código por mi cuenta para ver funcionar mi pantalla. Al final me quedé atascado porque era demasiado difícil, así que me sumergí de lleno en C++20 y los protocolos de telemetría para superar ese obstáculo. A partir de ahí construí esta versión (release) que quiero compartir con ustedes, ¡sin dolores de cabeza! Hoy corro con una base PXN VD10 y un volante GT-ONE. Ahora que mi SF1000 está descansando, dejo este proyecto en manos de la comunidad: si tienen algún comentario o feedback, estaré encantado de leerlo.

🇫🇷 Français


L'histoire derrière ce projet

Salut ! Je suis un simracer d'environ 56 ans et j'adore les jeux sur PC et console, en particulier le simracing. J'avais un volant Thrustmaster SF1000 (que j'ai maintenant mis au repos), et sous Linux, son écran refusait tout simplement de fonctionner. Sous Windows, on a plein de choix qu'on n'a pas ici sous Linux. Comme je voulais vraiment voir mon écran s'allumer et fonctionner comme il se doit, j'ai commencé à chercher des posts pour le faire marcher. Toutes les pistes menaient à Wine et SimHub — que j'adore sous Windows, mais comme il n'est pas natif sur Linux, ça donne vite mal à la tête quand ça ne tourne pas rond. J'ai donc décidé d'écrire quelques lignes de code par moi-même pour faire fonctionner l'écran. J'ai fini par bloquer car c'était trop difficile, alors je me suis plongé dans le C++20 et les protocoles de télémétrie pour franchir cet obstacle. À partir de là, j'ai créé cette release que je veux partager avec vous, sans prise de tête ! Aujourd'hui, je roule avec une base PXN VD10 et un volant GT-ONE, et je suis content d'avoir aidé Oleg Makarenko (JacKeTUs) en lui fournissant les paramètres de cette base pour son support dans le noyau Linux (hid-universal-pidff / linux-steering-wheels). Maintenant que mon SF1000 est au repos, je laisse ce projet à la communauté : si vous avez des retours, j'en serai ravi.

---

## Credits & Community Acknowledgements / Ringraziamenti

Special thanks to **Tomasz Pakuła** and **Oleg Makarenko (`JacKeTUs`)**, maintainers of `hid-universal-pidff` and `linux-steering-wheels`, for bringing modern Direct Drive wheelbase and HID Force Feedback support to the mainline Linux kernel.

Un ringraziamento speciale a **Tomasz Pakuła** e **Oleg Makarenko (`JacKeTUs`)**, manutentori di `hid-universal-pidff` e `linux-steering-wheels`, per aver portato il supporto nativo alle basi Direct Drive e al Force Feedback HID nel kernel Linux.
