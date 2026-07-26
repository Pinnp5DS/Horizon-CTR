# Horizon CTR

*A custom home menu replacement for Nintendo 3DS homebrew, built with libctru / citro2d.*
*Un menu d'accueil personnalisé pour le homebrew Nintendo 3DS, développé avec libctru / citro2d.*

---

## 🇬🇧 English

### What it is
Horizon CTR is a homebrew application for the Nintendo 3DS that mimics a custom home menu / launcher. It runs alongside (not instead of, unless you configure autoboot in Luma3DS) the real system Home Menu, and gives you a themed, animated interface to jump into your games, homebrew apps, and a few built-in tools.

### First launch: boot splash + setup wizard
- **Boot splash**: a fullscreen image is shown for 5 seconds on the top screen, with a black-on-white loading bar on the bottom screen.
- **First-time setup wizard** (5 steps), shown only if no valid configuration is found:
  1. **Language** — choose your language.
  2. **Profile** — set your username and pick an avatar color.
  3. **Privacy** — a short notice explaining that all data stays local on the SD card; must be accepted to continue.
  4. **Preparation** — an automatic loading screen while the menu gets ready.
  5. **Done** — confirmation screen before entering the main menu.

### Available languages
- **English**
- **Français (France)**
- **Français (Canada)**

(Language can be changed anytime later from System Settings.)

### Main menu
A horizontally scrollable row of tiles at the top, plus a bottom dock with quick-access icons, and a profile button. Selection can be done with D-Pad/Circle Pad, touch screen, or a mix.

### Preinstalled apps / tiles
- **Game Cartridge** — automatically detects and launches an inserted physical game cartridge (reads its icon/title via SMDH).
- **Internet Browser** — a minimal real browser: enter a URL, it performs an actual HTTP request and displays the raw page content.
- **FBI (File Manager)** — a simple SD card file browser (NAND/TWL/system-title browsing is shown but disabled/restricted).
- **Homebrew Launcher** — exits back to the Homebrew Launcher.
- **Youtube** — a URL-only "player" screen: you type in a video URL (no search, no browsing), it checks the address is reachable and shows a play/status indicator. A default shortcut URL (`bitview.net`) is preset and labeled **"YTB"**.
- Any additional **homebrew apps found on the SD card** are automatically detected and added as extra tiles (up to 8), each with its own icon and name read from its SMDH.

### Bottom dock (quick access)
Six icon shortcuts, including: Miiverse (demo screen), Homebrew Store (demo screen), Photos gallery (demo screen), System Settings, and a Power menu (Sleep / Restart app / Power off).

### System Settings
- Interface **Theme**: Light / Dark (auto-adjusts text color for readability).
- **System Language** (see above).
- **Data Management** — shows SD card free/total space.
- **Application Management** — show/hide any tile from the main menu.
- **Reset launcher** — returns to the main menu / selection state.
- A few settings rows are shown as placeholders ("Not available") for features not yet implemented (Airplane mode, Bluetooth audio, Screenlock, Parental controls, Support).

### Profile
Set a username and an avatar color (3 preset colors), accessible from the top-left profile icon.

### Data & crash handling
- Configuration is stored at `sdmc:/3ds/horizon-ctr/config.json` (username, theme, language, avatar color, etc.). The folder is created automatically on first run if missing.
- If the app crashes (segfault, abort, etc.), a crash report is written to `sdmc:/3ds/horizon-ctr/crash/` as `crash.log` (full history) and `crash.txt` (latest, human-readable).

### Hidden developer menu
A secret button combo opens a "Rosalina-style" placeholder developer menu (for show/demo purposes).

### Running it
Compile to a `.3dsx` and either run it from the Homebrew Launcher, or rename it to `boot.3dsx` and place it at `sdmc:/3ds/boot.3dsx` — combined with Luma3DS's `autoboot_mode = 3ds` setting, this makes the console boot straight into Horizon CTR instead of the real Home Menu.

---

## 🇫🇷 Français

### Qu'est-ce que c'est
Horizon CTR est une application homebrew pour Nintendo 3DS qui imite un menu d'accueil personnalisé. Elle tourne en parallèle du vrai Home Menu du système (ou à sa place si l'autoboot Luma3DS est configuré), et propose une interface animée et personnalisable pour accéder à vos jeux, vos applications homebrew, et quelques outils intégrés.

### Premier lancement : écran de démarrage + assistant de configuration
- **Écran de démarrage (boot splash)** : une image plein écran s'affiche pendant 5 secondes sur l'écran du haut, avec une barre de chargement noire sur fond blanc sur l'écran du bas.
- **Assistant de configuration** (5 étapes), affiché uniquement si aucune configuration valide n'est trouvée :
  1. **Langue** — choix de la langue.
  2. **Profil** — pseudo et couleur d'avatar.
  3. **Confidentialité** — note expliquant que toutes les données restent en local sur la carte SD ; acceptation obligatoire pour continuer.
  4. **Préparation** — écran de chargement automatique pendant la préparation du menu.
  5. **Fini** — écran de confirmation avant d'entrer dans le menu principal.

### Langues disponibles
- **English**
- **Français (France)**
- **Français (Canada)**

(La langue peut être changée à tout moment depuis les Paramètres système.)

### Menu principal
Une rangée de tuiles défilante horizontalement en haut, un dock en bas avec des raccourcis, et un bouton de profil. Navigation possible au D-Pad/Circle Pad, à l'écran tactile, ou les deux.

### Applications préinstallées
- **Cartouche de jeu** — détecte et lance automatiquement une cartouche physique insérée (lit son icône/titre via le SMDH).
- **Navigateur Internet** — un navigateur minimal mais réel : on saisit une URL, une vraie requête HTTP est effectuée et le contenu brut de la page s'affiche.
- **FBI (Gestionnaire de fichiers)** — un explorateur de fichiers simple pour la carte SD (la navigation NAND/TWL/titres système est affichée mais restreinte).
- **Homebrew Launcher** — quitte l'application et retourne au Homebrew Launcher.
- **Youtube** — un écran "lecteur" fonctionnant uniquement par saisie d'URL (pas de recherche ni navigation) : on tape l'adresse d'une vidéo, l'appli vérifie qu'elle est joignable et affiche un indicateur de lecture/statut. Une URL par défaut (`bitview.net`) est préconfigurée et affichée sous le nom **"YTB"**.
- Toute **application homebrew présente sur la carte SD** est automatiquement détectée et ajoutée en tuile supplémentaire (jusqu'à 8), avec son icône et son nom lus depuis son SMDH.

### Dock du bas (accès rapide)
Six raccourcis, dont : Miiverse (écran de démo), Boutique Homebrew (écran de démo), Galerie photos (écran de démo), Paramètres système, et un menu Alimentation (Veille / Redémarrer l'appli / Éteindre).

### Paramètres système
- **Thème** de l'interface : Clair / Sombre (le texte s'adapte automatiquement pour rester lisible).
- **Langue du système** (voir ci-dessus).
- **Gestion des données** — espace libre/total de la carte SD.
- **Gestion des applications** — afficher/masquer n'importe quelle tuile du menu principal.
- **Réinitialiser le launcher** — retour à l'état de sélection du menu principal.
- Certaines options sont affichées à titre indicatif ("Non disponible") pour des fonctionnalités pas encore implémentées (Mode avion, Audio Bluetooth, Verrouillage écran, Contrôle parental, Assistance).

### Profil
Définir un pseudo et une couleur d'avatar (3 couleurs prédéfinies), accessible depuis l'icône de profil en haut à gauche.

### Données & gestion des plantages
- La configuration est stockée dans `sdmc:/3ds/horizon-ctr/config.json` (pseudo, thème, langue, couleur d'avatar, etc.). Le dossier est créé automatiquement au premier lancement s'il n'existe pas.
- En cas de plantage (erreur mémoire, abandon, etc.), un rapport est écrit dans `sdmc:/3ds/horizon-ctr/crash/` sous forme de `crash.log` (historique complet) et `crash.txt` (dernier rapport, lisible).

### Menu développeur caché
Une combinaison de touches secrète ouvre un menu développeur factice de type "Rosalina" (à but de démonstration).

### Lancer l'application
Compilez en `.3dsx` puis lancez-la depuis le Homebrew Launcher, ou renommez-la en `boot.3dsx` et placez-la dans `sdmc:/3ds/boot.3dsx` — combiné avec l'option `autoboot_mode = 3ds` de Luma3DS, la console démarre alors directement sur Horizon CTR au lieu du vrai Home Menu.
