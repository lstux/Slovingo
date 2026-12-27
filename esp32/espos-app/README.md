# Slovingo, module EspOS

Les cours Slovingo (fiches, dialogues, vocabulaire, exercices, carte) sous forme d'app pour [EspOS](https://github.com/lstux/espos). Un seul fichier `slovingo.elf` sert à toutes les cartes ESP32-S3 avec PSRAM et écran tactile : la taille de l'écran est lue au lancement, et le tactile, les touches, le réseau et les fichiers viennent d'EspOS.

![Quelques écrans](docs/ecrans.png)

## Installer

1. EspOS 0.9.0 ou plus récent (il faut `eos_http_get` et `eos_jpeg_decode`), connecté au WiFi.
2. Copier `slovingo.elf` dans `/data/bin` ou `/sd/bin`, par la page web de la carte par exemple.
3. Lancer « slovingo » depuis la liste des apps, ou taper `slovingo` dans le terminal.

## Utiliser

- Au doigt : toucher, faire défiler, balayer vers la gauche ou la droite pour changer de page, de fiche ou de série.
- Au clavier ou à la manette : haut et bas choisissent, OK ou Entrée valide, gauche et droite changent de page, Échap ou Retour revient.
- Une phrase avec trois petits points a une explication mot à mot : toucher la phrase. Les traductions du vocabulaire sont cachées au départ.
- Les exercices d'écoute ne sont pas proposés : il n'y a pas de son.

Les fichiers ouverts une fois restent lisibles sans réseau. Ils sont gardés dans `/sd/slovingo` s'il y a une carte SD, sinon dans `/data/slovingo`. Pour tout avoir d'avance, copier le contenu du dossier `api/` d'un cours dans `/sd/slovingo/<cours>/` (par exemple `sk-fr-kids`), et `courses.json` dans `/sd/slovingo/`. « Vider le cache » efface aussi ces copies, mais pas les scores.

## Réglages

`/data/slovingo/settings.txt`, à modifier avec l'éditeur d'EspOS :

| Ligne | Au départ | Rôle |
|---|---|---|
| `site=` | `https://lstux.github.io/Slovingo/` | le dossier de `courses.json` |
| `course=` | vide | le dossier `api/` du cours, rempli quand on le choisit. Une adresse complète est acceptée. |
| `name=` | `Líška` | le prénom utilisé dans les cours |
| `questions=` | `10` | le nombre de questions d'une série |
| `cache_hours=` | `12` | l'âge auquel un fichier est téléchargé de nouveau |

Les scores sont dans `scores.txt` et les jours de suite dans `days.txt`, au même endroit.

## Compiler

Avec ESP-IDF 5.5 actif, depuis le dépôt d'EspOS :

```sh
tools/build.sh elf onx2432g028 <Slovingo>/esp32/espos-app/slovingo
```

Le résultat est `build/onx2432g028/elf-slovingo/slovingo.app.elf`, à renommer en `slovingo.elf`. Il convient à toutes les cartes ESP32-S3.

`slovingo/assets.c` (polices, mascottes, pictogrammes) vient de `tools/gen_assets.py`, qui réutilise les dessins de `../twatch-app`.

## Vérifier

`tests/test_emulator.py` lance le module dans l'émulateur ESP32-S3 avec de vrais cours servis par l'ordinateur. Le mode d'emploi est en tête du fichier.

| Fichier | Contenu |
|---|---|
| `slovingo.c` | la boucle, le tactile et les touches, les écrans simples, le chargement |
| `reader.c`, `quiz.c`, `map.c` | la lecture, les exercices et le score, la carte |
| `ui.c` | le dessin par bandes : boîtes, textes, images, défilement |
| `data.c`, `json.c` | téléchargements, copies, réglages, scores, lecture du JSON |
