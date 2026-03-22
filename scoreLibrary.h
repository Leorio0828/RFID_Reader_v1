#ifndef MELODY_DATA_H
#define MELODY_DATA_H

#include <vector>
#include <string>

struct Note {
    std::string pitch;
    float beats;
};

struct Song {
    std::string name;
    std::vector<Note> notes;
};

static inline const std::vector<Song> SONG_LIBRARY = {
    {
        "twinkle", {
            {"C4", 1.0}, {"C4", 1.0}, {"G4", 1.0}, {"G4", 1.0}, 
            {"A4", 1.0}, {"A4", 1.0}, {"G4", 2.0}
        }
    },
    {
        "alert", {
            {"A5", 0.2}, {"0", 0.1}, {"A5", 0.2}, {"0", 0.1}
        }
    },
    {

        "doraemon", {
            {"G3", 0.5}, {"C4", 0.25}, {"C4", 0.25}, {"C4", 0.5}, {"E4", 0.5}, {"A4", 1.5}, {"E4", 0.5}, {"G4", 2}
        }
    },
    {
         "mario_die", {
            {"E4", 0.25}, {"E4", 0.25}, {"R", 1.5}, {"D4", 0.75}, {"D4", 0.75}, {"C4", 4}
        }

    }
};

#endif