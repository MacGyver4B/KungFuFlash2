# Magic Desk 16, manual MPE and extended EasyFlash implementation

This PR now supplies the firmware implementation and tests. See
[MHS-CONTRIBUTION.md](MHS-CONTRIBUTION.md) for behavior, build instructions,
testing scope and licensing.

MPE is [Mean Hamster Power Engine](https://meanhamster.com/games/mpe-power-engine).
The host selects its C64 receiver and STM32 module from portable MGC1 packages
and retains legacy KFP1 support. The same portable file can contain the Teensy
runtime and share matching game content. Native KFM1 ABI 8 stays unchanged.
Prism+ renderer source and commercial game assets remain outside this firmware
contribution.

The contribution includes Type-85 cartridges through 2 MiB and experimental
read-only Type-32 EasyFlash images at 2 MiB/4 MiB. The
[public format proposal and VICE patch](https://github.com/ziggystar12/MHS-GAME-SUPPORT/pull/1)
describe the extended EasyFlash format.

The reader and extended-CRT loader now use qualified 2.H17 source. This PR
includes the current upstream main and has a separate 2.C02 manual-launch build.
Eight software suites and all five current KFF2 packages pass their reader
checks. The owner reported the released 2.H17 updater working; exact PR-updater
hardware acceptance and a specific large-CRT hardware test remain pending.
