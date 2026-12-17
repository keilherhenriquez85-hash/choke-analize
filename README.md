# ChokeAnalyzer

A *Geometry Dash* mod built with **Geode** that tracks deaths exclusively in **Normal Mode**, highlights top choke points, and provides a configurable **RobTop-style** menu and live HUD.

## Features

* **Normal Mode Death Tracking**: Counts deaths only when dying in Normal mode (one count per attempt) and calculates averages, current streak, best streak, and death share percentage.
* **Automatic Level Session Reset**: Resets level session stats to zero upon exiting a level or starting a new level session so old data never carries over.
* **RobTop-Style Layered UI**: Multi-layer rounded buttons and panels featuring an outer white border/glow, dark outline, and inner beveled body.
* **Configurable Live HUD (`HUD` Tab)**:
  * Live HUD preview inside the menu.
  * Toggle Top 1 or Top 3 choke rows, average percentage, streaks, and background box.
  * Adjust screen corner (`TOP RIGHT`, `TOP LEFT`, `BOT RIGHT`, `BOT LEFT`) and HUD scale.
* **Theme & Look Customizer (`LOOK` Tab)**:
  * Switch between **Dark Red**, **Classic GD**, **Geode**, and **Rainbow** themes.
  * Options to highlight Top #1, ignore early deaths (`<= 2%`), show share percentages, and toggle the live HUD.

## Requirements & Building

* **Geode SDK** (`geode` `6.1.0` target)
* **Geometry Dash** (`2.2091`)

To build the mod:

```bash
geode build
