# CPU clock driver (from Pulse 0.2)

`ngclk.ldd` and `ngck.dll` are the driver of the Pulse overclocking app
(Pulse 0.2, `pld01.ldd` and `pl01.dll`, (c) 2005 zg), taken from its SIS
package. Options > Performance > CPU clock sends its one-byte commands to the
logical device "PLD01" that this driver creates (`ngshell_symbian.cpp`,
`ngshell_set_cpu_clock`).

They are renamed so that `gta3.sis` never installs a file that Pulse's package
owns: `ngclk.ldd` is `pld01.ldd` with its import changed from
`PL01[1000ec8B].DLL` to `NGCK[1000ec8B].DLL` (the same length; the import
section is outside the checksummed code), and `ngck.dll` is `pl01.dll`
unchanged. Both go to `!:\System\Libs\` (`launcher/CMakeLists.txt` adds them
to the package when they are here).

The game tries Pulse's driver first (`PLD01`, then `C:` and `E:\System\Libs\PLD01.LDD`)
and its own copy last, so a phone with Pulse keeps using Pulse's. The device
is called "PLD01" either way: whichever copy is loaded first, Pulse and the
game both open it.

Redistributing the driver in `gta3.sis` is fine (confirmed by the project
owner, 2026-12-13). Without these files the CPU clock option works only where
Pulse is installed.
