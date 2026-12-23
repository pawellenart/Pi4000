CPUSPEED - PI4000'S CPU SPEED FROM THE SHELL (v1.52)
====================================================

Pi4000 can run the Amiga's CPU at full speed or like a real 68000 to
68060: F11 -> System -> CPU speed. CPUSpeed does the same from a Shell
or a script - handy for games and demos that need a slower CPU, while
Workbench keeps running at full speed.

  CPUSpeed              shows the CPU speed in use
  CPUSpeed A1200        sets one: FULL, A4000, A3000, A1200, A500 ...
  CPUSpeed LIST         lists them all
  CPUSpeed RESTORE      back to the speed before the first change

The speed holds until power-off or until it is changed in the F11 menu.
It is not saved on the card (the menu's "Save" does that).

INSTALL
-------
Copy CPUSpeed to C: once, in a Shell, in this folder:
  copy CPUSpeed C:
(Make the folder "tools" a drive first: F11 -> Drives -> a free DH ->
[tools], then Save.)

WITH WHDLOAD
------------
In a game's tooltypes (or WHDLoad.prefs for all games):
  ExecuteStartup=CPUSpeed A1200
  ExecuteCleanup=CPUSpeed RESTORE
The game then runs like on an A1200, and the speed goes back afterwards.

Return codes: 0 ok, 10 unknown speed, 20 not Pi4000 (needs v1.52 or newer).
