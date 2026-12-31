/*
 * The PC settings panel's texts: English, as pc_menu.cpp has them, then French, German, Italian and Spanish
 * (PanelWords). A line has room for 54 characters on a 4K screen, a row's label for 19. In UTF-8 (CMakeLists.txt).
 */

#ifndef PS2HOST_PC_MENU_WORDS_H
#define PS2HOST_PC_MENU_WORDS_H

#include "ps2host/run.h"

namespace ps2host {

constexpr PanelWords kPanelWords[] = {
    {"PC SETTINGS", "RÉGLAGES PC", "PC-EINSTELLUNGEN", "IMPOSTAZIONI PC", "AJUSTES DE PC"},
    {"(ESC closes)", "(ÉCHAP ferme)", "(ESC schließt)", "(ESC chiude)", "(ESC cierra)"},
    {"Up/Down choose, Left/Right change", "Haut/Bas : choisir, Gauche/Droite : changer",
     "Hoch/Runter: wählen, Links/Rechts: ändern", "Su/Giù per scegliere, Sinistra/Destra per cambiare",
     "Arriba/Abajo: elegir, Izquierda/Derecha: cambiar"},
    {"Close", "Fermer", "Schließen", "Chiudi", "Cerrar"},
    {"Back", "Retour", "Zurück", "Indietro", "Volver"},

    {"Quit game", "Quitter le jeu", "Spiel beenden", "Esci dal gioco", "Salir del juego"},
    {"Do you really want to quit the game?", "Voulez-vous vraiment quitter le jeu ?", "Spiel wirklich beenden?",
     "Vuoi veramente chiudere il gioco?", "¿Seguro que quieres salir del juego?"},
    {"Yes", "Oui", "Ja", "Sì", "Sí"},
    {"No", "Non", "Nein", "No", "No"},
    {"Anything not saved will be lost", "Ce qui n'est pas sauvegardé sera perdu", "Nicht Gespeichertes geht verloren",
     "Quello che non hai salvato va perso", "Se perderá lo que no hayas guardado"},
    {"Turn %s ON?", "Activer %s ?", "%s einschalten?", "Attivare %s?", "¿Activar %s?"},
    {"Turn %s OFF?", "Désactiver %s ?", "%s ausschalten?", "Disattivare %s?", "¿Desactivar %s?"},
    {"Yes, restart the game", "Oui, redémarrer le jeu", "Ja, Spiel neu starten", "Sì, riavvia il gioco",
     "Sí, reiniciar el juego"},

    {"Off", "Non", "Aus", "No", "No"},
    {"On", "Oui", "An", "Sì", "Sí"},
    {"OFF", "NON", "AUS", "NO", "NO"},
    {"ON", "OUI", "AN", "SÌ", "SÍ"},
    {"Resolution", "Résolution", "Auflösung", "Risoluzione", "Resolución"},
    {"Original", "D'origine", "Original", "Originale", "Original"},
    {"The screen's", "De l'écran", "Des Bildschirms", "Dello schermo", "De la pantalla"},
    {"Aspect ratio", "Format d'image", "Bildformat", "Formato immagine", "Formato de imagen"},
    {"Fill the window", "Toute la fenêtre", "Ganzes Fenster", "Tutta la finestra", "Toda la ventana"},
    {"Fullscreen", "Plein écran", "Vollbild", "Schermo intero", "Pantalla completa"},
    {"Borderless window", "Fenêtre sans bordure", "Randloses Fenster", "Finestra senza bordi", "Ventana sin bordes"},
    {"V-sync", "Synchro verticale", "V-Sync", "V-sync", "V-sync"},
    {"Frame pacing", "Cadence régulière", "Gleichmäßiger Takt", "Ritmo regolare", "Ritmo regular"},
    {"Frame rate", "Images par seconde", "Bilder pro Sekunde", "Immagini al secondo", "Fotogramas/segundo"},
    {"30 (the game's)", "30 (du jeu)", "30 (des Spiels)", "30 (del gioco)", "30 (del juego)"},
    {"60 (the game's)", "60 (du jeu)", "60 (des Spiels)", "60 (del gioco)", "60 (del juego)"},
    {"Texture pack", "Pack de textures", "Texturpaket", "Pacchetto texture", "Paquete de texturas"},
    {"GPU boost", "Boost GPU", "GPU-Boost", "Boost GPU", "Boost GPU"},
    {"Details", "Détails", "Details", "Dettaglio", "Detalle"},
    {"Improved", "Améliorés", "Verbessert", "Migliorato", "Mejorado"},
    {"HD text", "Textes HD", "HD-Schrift", "Scritte HD", "Textos HD"},
    {"Volume", "Volume", "Lautstärke", "Volume", "Volumen"},
    {"Launcher", "Lanceur", "Launcher", "Launcher", "Lanzador"},
    {"When needed", "Si nécessaire", "Bei Bedarf", "Quando serve", "Cuando haga falta"},
    {"At every start", "À chaque démarrage", "Bei jedem Start", "A ogni avvio", "En cada inicio"},

    {"Controller", "Manette", "Controller", "Controller", "Mando"},
    {"Left/Right choose the controller button", "Gauche/Droite : choisir le bouton de la manette",
     "Links/Rechts: Taste des Controllers wählen", "Sinistra/Destra per scegliere il tasto",
     "Izquierda/Derecha: elegir el botón del mando"},
    {"Keyboard", "Clavier", "Tastatur", "Tastiera", "Teclado"},
    {"Enter, then the key for it", "Entrée, puis la touche voulue", "Eingabe, dann die gewünschte Taste",
     "Invio, poi il tasto da usare", "Intro y luego la tecla deseada"},
    {"press a key, Esc leaves it", "appuyez sur une touche, Échap annule", "Taste drücken, Esc bricht ab",
     "premi un tasto, Esc annulla", "pulsa una tecla, Esc cancela"},
    {"NONE", "AUCUN", "NICHT BELEGT", "NESSUNO", "NINGUNO"},
    {"DPAD UP", "DIRECTION HAUT", "STEUERKREUZ OBEN", "DIREZIONE SU", "DIRECCIÓN ARRIBA"},
    {"DPAD DOWN", "DIRECTION BAS", "STEUERKREUZ UNTEN", "DIREZIONE GIÙ", "DIRECCIÓN ABAJO"},
    {"DPAD LEFT", "DIRECTION GAUCHE", "STEUERKREUZ LINKS", "DIREZIONE SINISTRA", "DIRECCIÓN IZQUIERDA"},
    {"DPAD RIGHT", "DIRECTION DROITE", "STEUERKREUZ RECHTS", "DIREZIONE DESTRA", "DIRECCIÓN DERECHA"},
    {"CROSS", "CROIX", "KREUZ", "CROCE", "EQUIS"},
    {"CIRCLE", "ROND", "KREIS", "CERCHIO", "CÍRCULO"},
    {"SQUARE", "CARRÉ", "QUADRAT", "QUADRATO", "CUADRADO"},
    {"TRIANGLE", "TRIANGLE", "DREIECK", "TRIANGOLO", "TRIÁNGULO"},
    {"VIEW", "AFFICHAGE", "ANSICHT", "VISUALIZZA", "VISTA"},
    {"MENU", "MENU", "MENÜ", "MENU", "MENÚ"},
    {"UP ARROW", "FLÈCHE HAUT", "PFEIL OBEN", "FRECCIA SU", "FLECHA ARRIBA"},
    {"DOWN ARROW", "FLÈCHE BAS", "PFEIL UNTEN", "FRECCIA GIÙ", "FLECHA ABAJO"},
    {"LEFT ARROW", "FLÈCHE GAUCHE", "PFEIL LINKS", "FRECCIA SINISTRA", "FLECHA IZQUIERDA"},
    {"RIGHT ARROW", "FLÈCHE DROITE", "PFEIL RECHTS", "FRECCIA DESTRA", "FLECHA DERECHA"},
    {"SPACE", "ESPACE", "LEERTASTE", "SPAZIO", "ESPACIO"},
    {"ENTER", "ENTRÉE", "EINGABE", "INVIO", "INTRO"},
    {"BACKSPACE", "RETOUR ARRIÈRE", "RÜCKTASTE", "BACKSPACE", "RETROCESO"},
    {"LEFT SHIFT", "MAJ GAUCHE", "UMSCHALT LINKS", "MAIUSC SINISTRO", "MAYÚS IZQUIERDA"},
    {"RIGHT SHIFT", "MAJ DROITE", "UMSCHALT RECHTS", "MAIUSC DESTRO", "MAYÚS DERECHA"},
    {"LEFT CTRL", "CTRL GAUCHE", "STRG LINKS", "CTRL SINISTRO", "CTRL IZQUIERDO"},
    {"RIGHT CTRL", "CTRL DROITE", "STRG RECHTS", "CTRL DESTRO", "CTRL DERECHO"},
    {"LEFT ALT", "ALT GAUCHE", "ALT LINKS", "ALT SINISTRO", "ALT IZQUIERDO"},
    {"RIGHT ALT", "ALT GR", "ALT GR", "ALT GR", "ALT GR"},
    {"CAPS LOCK", "VERR MAJ", "FESTSTELLTASTE", "BLOC MAIUSC", "BLOQ MAYÚS"},
    {"INSERT", "INSER", "EINFG", "INS", "INSERT"},
    {"DELETE", "SUPPR", "ENTF", "CANC", "SUPR"},
    {"HOME", "DÉBUT", "POS1", "INIZIO", "INICIO"},
    {"END", "FIN", "ENDE", "FINE", "FIN"},
    {"PAGE UP", "PAGE PRÉC", "BILD AUF", "PAGINA SU", "RE PÁG"},
    {"PAGE DOWN", "PAGE SUIV", "BILD AB", "PAGINA GIÙ", "AV PÁG"},
    {"NUM POINT", "NUM POINT", "NUM KOMMA", "NUM PUNTO", "NUM PUNTO"},
    {"NUM PLUS", "NUM PLUS", "NUM PLUS", "NUM PIÙ", "NUM MÁS"},
    {"NUM MINUS", "NUM MOINS", "NUM MINUS", "NUM MENO", "NUM MENOS"},
    {"NUM TIMES", "NUM FOIS", "NUM MAL", "NUM PER", "NUM POR"},
    {"NUM DIVIDE", "NUM DIVISÉ", "NUM GETEILT", "NUM DIVISO", "NUM ENTRE"},
};
static_assert(InEveryLanguage(kPanelWords), "a text of the panel without one of its languages");

}  // namespace ps2host

#endif
