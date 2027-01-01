# Slovingo sur ESP32

Portage de Slovingo sur des appareils ESP32 à écran.

- `espos-app/` : module pour [EspOS](https://github.com/lstux/espos), un seul fichier pour les cartes ESP32-S3 à écran tactile. C'est la version à faire évoluer pour ces cartes.
- `espos/` : application EspOS pour le grand écran de l'ESP32-P4 (7", 1024×600), faite avec LVGL prêté par le système.
- `firmware/` : firmware Slovingo pour la LilyGo T-HMI (ESP32-S3, écran 2,8" tactile résistif, carte SD). Compilé en `.bin` et lancé depuis le [Launcher](https://github.com/bmorcelli/Launcher) (installation depuis la carte SD).
- `twatch-app/` : app Slovingo pour la LilyGo T-Watch 2020 v2 (fork `lstux/T-Watch-2020`).

Tous récupèrent en JSON les cours publiés via GitHub Pages.
