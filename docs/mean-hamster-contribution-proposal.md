# Magic Desk 16, manual MPE and extended EasyFlash implementation

This PR now supplies the firmware implementation and tests. See
[MHS-CONTRIBUTION.md](MHS-CONTRIBUTION.md) for behavior, build instructions,
testing scope and licensing.

MPE is [Mean Hamster Power Engine](https://meanhamster.com/games/mpe-power-engine).
The host loads package-supplied C64 receivers and compiled native modules.
Prism+ renderer source and commercial game assets remain outside this firmware
contribution.

The contribution includes Type-85 cartridges through 2 MiB and experimental
read-only Type-32 EasyFlash images at 2 MiB/4 MiB. The
[public format proposal and VICE patch](https://github.com/ziggystar12/MHS-GAME-SUPPORT/pull/1)
describe the extended EasyFlash format.
