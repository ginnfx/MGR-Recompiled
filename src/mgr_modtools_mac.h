// App menu side of the optional mod tools (src/mgr_modtools.h), packaged app only.
#pragma once

// "Convert PC Mod…": offers the mod tools download when missing, then converts
// a picked PC mod into a new folder in the mods root and shows the report.
void MgrConvertPcMod();

// "Reveal Mods Folder": shows the folder. While the mod tools are missing it
// first says once (until "Don't show this again") that PC mods need converting.
void MgrRevealModsFolder();
