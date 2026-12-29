Cilpa (alpha) @VER@ for Linux
A granular loop synthesizer. 51 presets.

You need: a 64-bit Intel or AMD computer, a Linux from 2018 or later, and a music app that loads
VST3 instruments, such as Ardour, Bitwig Studio or REAPER.
Cilpa's window also needs WebKitGTK for GTK 3. Many systems have it; the install script tells you if yours does not.

To install
1. Close your music app.
2. Unpack this download, open a terminal in its folder and run:   ./install.sh
   (Or copy the Cilpa.vst3 folder into .vst3 in your home folder.)
3. Open your music app and find Cilpa (alpha) among the VST3 instruments. If it is missing, rescan plug-ins.

Playing
Click the preset name to see all presets. Drag knobs up and down, Shift for fine steps, double-click to reset.

To remove it
Run   ./install.sh --remove   or delete the folder .vst3/Cilpa.vst3 in your home folder.

This is the first Linux version. It has been tried in Ardour 8 and Carla. If something looks or sounds wrong,
note which music app and Linux you use, and send a screenshot. A music app installed as a Flatpak or Snap may not
be able to show Cilpa's window.

Licences
Cilpa's own code is under the MIT License (LICENSE). Other parts are listed in THIRD-PARTY-LICENSES.txt.
VST is a registered trademark of Steinberg Media Technologies GmbH.
