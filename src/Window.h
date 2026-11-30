#pragma once
#include <filesystem>

namespace gore {
    // The maker's window on a scenario's actor: what the scenario already does
    // to him is played first, then shots, stabs, cuts and blows are aimed with
    // the mouse, time is run forward, and what was done can be saved as a
    // scenario beside the opened one. Returns when the window is closed.
    //
    // actions: a JSON list the window carries out in place of a person, then
    // closes, never shown: the maker's own test. Each entry is one of
    //   {"tool": "Machete slash"}                 choose a tool by its name
    //   {"set": {"damage": 40, "bite": 0.5, "spread": 4, "firedFrom": 6}}
    //   {"press": [u, v], "release": [u, v]}       the left button, in fractions of the picture (release: a drag)
    //   {"turn": [yaw, pitch], "distance": d}      the camera
    //   {"wait": seconds}                           time runs on
    //   {"picture": "name.png"}                    the lit picture, into the pictures folder
    //   {"save": "name"}                           the scenario, as the Save button writes it
    int openWindow(const std::filesystem::path& scenario,const std::filesystem::path& actions={},const std::filesystem::path& pictures={});
}
