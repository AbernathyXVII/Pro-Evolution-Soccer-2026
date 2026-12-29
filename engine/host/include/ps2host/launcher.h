/*
 * The launcher: the window where the player gives the image of their own disc, before the game's own. Everything the
 * game reads comes from that image, so without the right one there is nothing to start.
 */

#ifndef PS2HOST_LAUNCHER_H
#define PS2HOST_LAUNCHER_H

#include <string>

namespace ps2host {

class Disc;

/* The disc a port is made from (game.json's). */
struct GameDisc {
    std::string title;          // "Pro Evolution Soccer 5"
    std::string name;           // the same with the disc's code, "... (SLES-53544)"
    std::string executable;     // what the console boots from it, "SLES_535.44"
    std::string sha256;         // that file's, in lower case; "" when the port gives none: its name is enough then
};

/* What is wrong with an image, in words for the player; "" when it is the game's disc. */
std::string DiscProblem(Disc& disc, const GameDisc& game);
std::string DiscProblem(const std::string& path, const GameDisc& game);

/* Shows the launcher until the player starts the game (the image to play from) or closes it (""). `disc` is the image
   known so far, "" for none. The port's options marked for it (PortOption::launcher) can be chosen there too. */
std::string Launcher(std::string disc, const GameDisc& game);

}  // namespace ps2host

#endif  /* PS2HOST_LAUNCHER_H */
