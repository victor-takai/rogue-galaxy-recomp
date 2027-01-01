# The menu's pictures

The controllers of the F1 menu's Controls page, each 1248x1040: the
controller, clear outside its outline, and under it the top of a stick, which
the menu draws where the stick is pushed.

| Picture | Shown for | Its layout is from |
|---|---|---|
| `pad_ps2.png` | The keyboard, no controller, a PlayStation 3's, a Nintendo's | PCSX2's [`DualShock_2.svg`](https://github.com/PCSX2/pcsx2/blob/master/pcsx2-qt/resources/images/DualShock_2.svg) (GPL 3.0, as this repository is: `LICENSE` at its root) |
| `pad_xbox.png` | An Xbox controller and any other | [Gamepad Asset Pack](https://github.com/AL2009man/Gamepad-Asset-Pack) by Al. Lopez, `Xbox Series X Controller VSCView White.svg` (MIT, `LICENSE-gamepad-asset-pack.txt`) |
| `pad_ps4.png` | A DualShock 4 | The same pack, `DS4 V2 VSC SVG.svg` |
| `pad_ps5.png` | A DualSense | The same pack, `DualSense VSCView SVG.svg` |

Google's Gemini drew each over that layout, in the menu's colours and without
the makers' logos; the outside was then cleared, the sticks' tops taken out
and the colours brought down to 256. The outlines the menu lights the buttons
with (`src/ui/ui_pad_shapes.h`) are the SVG's own on the PlayStation 2's, and
read off the pictures on the others. No part of them comes from the game.
