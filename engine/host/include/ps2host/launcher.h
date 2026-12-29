/*
 * The launcher: the window where the player gives the image of their own disc, before the game's own. Everything the
 * game reads comes from that image, so without the right one there is nothing to start.
 */

#ifndef PS2HOST_LAUNCHER_H
#define PS2HOST_LAUNCHER_H

#include <string>
#include <vector>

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

/* For a port that can use files of another disc of the player's too, its texts in one more language say. Asks for that
   disc's image until it is the right one, and copies the files into `folder`. False, with the player told why, if they
   can't be copied; false too if the player gives none. For an option's set(), in the launcher. */
bool TakeFromDisc(const GameDisc& from, const std::vector<std::string>& files, const std::string& folder);

}  // namespace ps2host

#endif  /* PS2HOST_LAUNCHER_H */
