#pragma once

namespace studio {
// Panel IDs are persisted in the user's XnDock layout.
enum Panel { viewport=1, projectPanel, contentPanel, scenePanel, levelsPanel, detailsPanel,
             topView, bottomView, leftView, rightView };
inline constexpr char initialLayout[] =
    "XnDock 2 1\nwindow \"primary\" 96 1600 900 60 40 1360 800 0\n"
    "split h 0.73\nsplit v 0.68\ntabs 1 5 1 7 8 9 10\ntabs 2 2 2 3\n"
    "split v 0.56\ntabs 4 2 4 5\ntabs 6 1 6\n";
}
