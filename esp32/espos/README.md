# Slovingo pour EspOS

Pour les cartes ESP32-S3, voir plutôt `../espos-app/`.

Une application pour [EspOS](https://github.com/lstux/EspOS) sur les cartes à grand écran tactile (testée sur la Guition
JC1060P470, 7" 1024×600). Elle se copie sur la carte SD, sans reflasher le système.

Elle lit les cours publiés par le moteur (`courses.json` puis l'export de `src/export_api.py`) : choix du cours, séries,
fiches à lire avec leurs images, et les exercices écrits (choix multiple, mot manquant, mots à remettre dans l'ordre, mots
à relier). Ce qui a été reçu est gardé dans `/sd/slovingo`, pour continuer sans réseau.

La progression est gardée dans les réglages d'EspOS : meilleur score de chaque fiche, dernière fiche ouverte (« Continuer »),
jours de suite.

Pas encore là : le son (le site utilise la synthèse vocale du navigateur, que la carte n'a pas ; les exercices `listen`
sont laissés de côté), la carte d'aventure, le choix du prénom à l'écran (clé de configuration `slv_name`).

## Construire et installer

Il faut un clone d'EspOS avec le prêt de LVGL aux applications (`eos_lv.h`) et ESP-IDF 5.5 activé :

```bash
cd EspOS
tools/build.sh elf jc1060p470_rev3 /chemin/vers/Slovingo/esp32/espos/slovingo
```

Copier `build/jc1060p470_rev3/elf-slovingo/slovingo.app.elf` dans `/sd/bin/slovingo.elf` (gestionnaire de fichiers de la
page web d'EspOS), puis la lancer depuis les applications ou avec `slovingo` dans le terminal.

## Images

`slv_art.c` (mascottes du site, emoji Noto Color Emoji, SIL OFL) se régénère avec `python3 esp32/espos/tools/gen_art.py`.

## Polices

Montserrat (SIL OFL) avec le latin étendu, générées par `lv_font_conv` : `slv_font_*.c`.
