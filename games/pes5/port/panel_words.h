/*
 * The settings panel's own texts of Pro Evolution Soccer 5 (overrides.cpp, mods.h) in the languages of its disc: English,
 * as they are there, French, German, Italian, Spanish. In UTF-8 (CMakeLists.txt).
 */

#pragma once

#include "ps2host/run.h"

constexpr ps2host::PanelWords kPanelWords[] = {
    {"Language", "Langue", "Sprache", "Lingua", "Idioma"},
    {"ENGLISH", "ANGLAIS", "ENGLISCH", "INGLESE", "INGLÉS"},
    {"FRENCH", "FRANÇAIS", "FRANZÖSISCH", "FRANCESE", "FRANCÉS"},
    {"GERMAN", "ALLEMAND", "DEUTSCH", "TEDESCO", "ALEMÁN"},
    {"ITALIAN", "ITALIEN", "ITALIENISCH", "ITALIANO", "ITALIANO"},
    {"SPANISH", "ESPAGNOL", "SPANISCH", "SPAGNOLO", "ESPAÑOL"},
    {"The game's texts and commentary, from the next start", "Textes et commentaires du jeu, au prochain démarrage",
     "Texte und Kommentar des Spiels, ab dem nächsten Start", "Testi e telecronaca del gioco, dal prossimo avvio",
     "Textos y comentarios del juego, en el próximo inicio"},
    {"Mods", "Mods", "Mods", "Mod", "Mods"},
    {"The game restarts when a mod is turned on or off", "Activer ou désactiver un mod redémarre le jeu",
     "Nach dem Umschalten einer Mod startet das Spiel neu", "Attivare o disattivare una mod riavvia il gioco",
     "Activar o desactivar un mod reinicia el juego"},
    {"Installed", "Installés", "Installiert", "Installate", "Instalados"},
    {"NO MODS", "AUCUN MOD", "KEINE MODS", "NESSUNA MOD", "NINGÚN MOD"},
    {"A mod is a folder inside 'mods', beside the game", "Un mod est un dossier dans 'mods', à côté du jeu",
     "Eine Mod ist ein Ordner in 'mods' neben dem Spiel", "Una mod è una cartella in 'mods', accanto al gioco",
     "Un mod es una carpeta en 'mods', junto al juego"},
    {"Official crests and logos", "Écussons et logos officiels", "Offizielle Wappen und Logos",
     "Stemmi e loghi ufficiali", "Escudos y logotipos oficiales"},
};
static_assert(ps2host::InEveryLanguage(kPanelWords), "a text of the panel without one of its languages");
