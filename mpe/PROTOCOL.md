# KFF2 custom firmware architecture (P20 / ABI 8)

P21 retains this wire protocol and adds the Doom module profile and KFD1
content directory described in [DOOM.md](DOOM.md). KFM header `reserved[0]`
is now the memory profile: 0 is the original Monkey layout below; 1 gives Doom
160 KiB code, 448 KiB data starting at `0x24028000`, and 416 KiB guest RAM
starting at `0x24098000`. Other reserved words remain zero. Package IDs are zero-padded MONKEY, LOOM, SQ3, LSL2, COLONEL, DOOM or HAMSTEROS.
Firmware checks each package against its module profile before loading.
KFP1 v2 adds an independently CRC-checked LZ4/raw block index; see the reader
header and reusable packer for its exact layout. The P20 receiver protocol
remains compatible with existing packages.

## Ownership and memory

The KFF2 menu recognizes an exact `.MPE` extension and selects CFG_MPE, an
appended boot type preserving existing saved-config values. It validates a
portable MGC1 package carrying a KFF2 target or a legacy KFP1 package and its
embedded receiver, then uses the upstream direct PRG
loader. The firmware waits for the receiver's KFM1 request before replacing
the EasyFlash USB handler: the upstream loader's final trampoline still uses
IO2 RAM. The C64 program and all graphics then execute/read from C64 RAM.

| STM32 address | Reservation |
| --- | --- |
| 0x24000000–0x2401FFFF | RAM-loaded code/constants, 128 KiB |
| 0x24020000–0x2407FFFF | Initialized data/BSS/workspace, 384 KiB |
| 0x24080000–0x240FFFFF | Game resource arena, 512 KiB |
| Existing ITCM/DTCM | KFF2 firmware, IO handlers, filesystem, 48 KiB stack reserve |
| AHB SRAM after the existing 64 KiB dat_buf | Checked 12-block game cache, reader state and cartridge SD indexes; total AHB allocation 125,152 / 131,072 bytes |

The firmware invalidates the cartridge buffer signature and removes ROM
mapping before reusing AXI SRAM. KFM1 is a new image format, with a 64-byte
header, fixed address/bounds checks, header CRC and payload CRC. The loader
zeros BSS and synchronizes instruction/data caches before entering RAM code.
Modules are trusted native code; CRCs detect corruption, not hostile code.

## Single-file package

Legacy KFP1 uses `.MPE` for the KFF2 single-game workflow. Portable `.MPE` files
retain the MGC1/MVM outer format and add KFF2's native target directory; see
[PORTABLE-MPE.md](../docs/PORTABLE-MPE.md). A legacy Teensy image with no KFF2
target still fails KFF2 admission. Selecting a target keeps the existing KFM1
ABI 8 and synthesizes the following KFP reader state only in memory.
The 128-byte little-endian header contains the following 32-bit fields:

| Byte | Field |
| --- | --- |
| 0, 4, 8, 12, 16 | KFP1 magic, version 1, header bytes 128, exact file size, KFF2 platform tag |
| 20, 24, 28 | Client absolute offset (128), byte size, CRC32 |
| 32, 36, 40 | KFM1 module absolute offset, byte size, CRC32 |
| 44, 48, 52 | Packed game absolute offset, decoded byte size, full decoded CRC32 |
| 56, 60 | Block size 4096, header CRC32 calculated with this field zero |
| 64–79 | Zero-padded ASCII game ID MONKEY |
| 80–127 | Reserved zero bytes |

Client, module and game follow contiguously with no trailing bytes. Each game
block stores a little-endian decoded CRC32 followed by up to 4096 raw bytes;
the last block may be short. Admission bounds the entire file to 64 MiB and
the client/module to their RAM reservations. Native entry checks remain KFM1,
now with ABI 8, a video-standard callback, native loading-display callback,
and trailing metric/diagnostic callbacks. ABI 8 includes the cold comparison protocol; the P20 receiver also checks
the prototype identifier.
ABI 4, 5, 6 and 7 modules from P7/P8/C1, P9, P10 and P11
are rejected even with valid checksums.
Client and module CRCs are checked before their execution. Each decoded game
block is checked before it reaches the engine; the host verifier additionally
checks the full game checksum. A 12-slot cache retains 4096-byte checked blocks,
evicting the least recently used block. A refill becomes valid only after its
CRC passes; failure leaves the victim invalid. The `.sram2.2` allocation is
explicitly initialized on mount. Fully cached reads, including reads crossing
block boundaries, need no SD handoff.
All runtime offsets/counts are checked before arithmetic or storage access.

The retained package file supplies `/MPE/MONKEY.SC4` through a read-only virtual
handle. It needs no extraction or loose content files. Writes, save rotation,
restore and backup recovery use `/VMS/SCUMMVM/SAVES/` as before. The save tree is
created at startup without truncating any existing file.

The separately gated Type-85 CRT mode imports the complete published fac4317
implementation, including the fresh-CC4 DMA resume. It uses the 1 MiB buffer
as a cache for up to 2 MiB of ROM; it does not share the MPE execution arena
while a game is running. No direct VIC-II cartridge fetch mode is added.

## C64 protocol

| Address | Direction | Purpose |
| --- | --- | --- |
| $DFF0–$DFF4 | C64 write, before takeover | KFM1 followed by $A5 |
| $DF00–$DF03 | C64 read | KFM1 capability identifier |
| $DF04 | C64 read | 1 loading; 2 engine entered |
| $DF05 | C64 read | Picture available |
| $DF06 | Read/write | Picture sequence / acknowledgement |
| $DF07 | C64 read | Storage pause request; zero releases the C64 wait |
| $DF08–$DF0C | C64 read | Error and detail |
| $DF0D | C64 read | Input overflow latch |
| $DF0E–$DF0F | C64 read | ABI 8 and release $19 (BCD) |
| $DF10–$DF13 | C64 write | Four-byte existing MHS input message |
| $DF14 | C64 write | Commit input with displayed picture sequence |
| $DF15 | C64 write | One grants storage; zero acknowledges release and completed raster resync |
| $DF16 | C64 read | First Prism+ packet submitted; enables frame-end storage protocol |
| $DF18 | C64 read | Desktop input queue capacity: bit 7 advertises the feature, bits 0–4 give free slots; zero for game receivers |
| $DF19 | C64 read | Zero refillable, one queue ready, two picture complete, three DMA owns queue |
| $DF1E | C64 write | Border DMA grant, bound to the current picture sequence |
| $DF1F | C64 read | One during the DMA hold; zero after release |
| $DF90–$DF9C | C64 read | Immutable 13-byte picture header |
| $DF9D–$DF9E | C64 read | Two header checksum bytes |
| $DF20 | C64 read | SID sequence; odd means being updated |
| $DF21–$DF3A | C64 read | Retrigger mask and 25 SID registers |
| $DF40–$DF43 | C64 read | Last completed upload duration, microseconds |
| $DF50 | C64 read | Loading sequence; odd means being updated |
| $DF51–$DF55 | C64 read | Loading stage, percent, X low/high, Y |
| $DF60–$DF87 | C64 read | Forty loading status characters in C64 screen codes |
| $DF8A | C64 read | One requires independent C64 verification of a cold map |
| $DF8B | Read/write | Select expected-byte chunk 0–240; $FF means unselected/invalid |
| $DF8C | Read/write | Matching picture sequence confirms the completed C64 comparison |
| $DE00–$DE7F | C64 read | Stable expected bytes of the selected cold chunk; unselected/out-of-range bytes in this lower half return $FF |
| $DE80–$DEFF | C64 read | Fixed preflight pattern: ((low address - 128) * 73 + 37) modulo 256 |
| $DF8D | C64 read | One when timing snapshot is frozen and the engine is paused |
| $DF8E | C64 write | One requests foreground pause/timing snapshot (F1, RESTORE or error) |
| $DFA0–$DFD7 | C64 read | Fourteen frozen little-endian u32 timing/counter fields |

The firmware validates the entire packet, then foreground `video_busy` calls
prepare up to 640 immutable address/value words in DTCM. Only publication
of DF19=1 makes a queue available to the C64. The CPU sees the header and
its checksums before DF05 announces the pending picture. Checksum A starts
at the picture sequence, B at zero; each of the 13 bytes updates
`A=(A+byte)&255; B=(B+A)&255`. The C64 retries a failed header three times
before EC. EB rejects invalid headers or firmware packet structure.

DF19 stays nonzero for the complete lifetime of a published queue:
READY=1 becomes OWNED=3 at grant, then becomes READY=1 for a partial pair
or EMPTY=0 for a drained queue only after /DMA is released. Final packet
completion remains 2. This prevents foreground from replacing a live queue
when an interrupt falls between its active-state and DF19 reads. Release
deferral also retains OWNED. The regression injects this interleaving at
every queue, before/after settling and after the first write/readback,
then compares the entire resulting C64 map.

At frame end, before input work, the C64 grants only when the raster is
250 or later or below 8. A matching DF1E sequence starts DMA only if the
queue is ready and storage is idle. KFF2 installs its early-phase DMA handler
and asserts /DMA. The firmware loads address/data output latches with the pins still
in input mode, during settling and after readback. The following transfer
IRQ enables the prepared pins without writing a new address/data value in
the setup window. An ordinary mailbox read can reuse the data latch between
grants, so every settling IRQ prepares it again. Each
byte is written and read back on successive available bus cycles. A mismatch
retries the pair, with EF after three failures. Detail packs destination
address in bits 31–16, expected byte in 15–8 and actual byte in 7–0.

The acquisition and three settling IRQs do not drive address/data. Each subsequent write
or read returns the address/data pins to input and R/W high at phi2-low.
The firmware uses separate write/read IRQ entry points and pre-stages the next word.
The handler checks a 1400 us TIM2 deadline after releasing the transfer pins
and on late or BA-denied cycles. Phase/release/settle dispatch and TIM2 reads
are outside the critical address setup path. One final cycle may complete
at the deadline before the following release IRQ.
Final readback, expiry or error queues a release for a separate IRQ. That IRQ
does bookkeeping before its edge check, then restores the regular handler and
/DMA high at a fresh phi2-low. A late release retains `active` and defers to
another IRQ so foreground cannot replace the queue while the C64 is held.
The firmware publishes the next queue status and clears DF1F after /DMA goes high.

Address setup later than COMP2 is skipped, incrementing a late-cycle
counter. The independent release IRQ is admitted no later than COMP2, placing
bookkeeping after the physical edge. Byte read/write release still uses COMP1.
Three consecutive expired grants with no verified byte progress latch EE;
detail is the late-cycle count. A partly completed pair resumes next grant.
Normally deadline detection/release add up to two bus cycles to the budget;
late release deferral can add further IRQs. The VICE deadline stress uses the
normal 1.4 ms plus two-cycle budget; it does not execute MCU guards. Host tests
separately inject late setup and release through the actual installed IRQs.
Queue parsing/address validation never run in the IRQ. Shared foreground/IRQ
state is volatile with publication barriers.

When all queued words and the packet terminator have been consumed, DF19=2
allows the C64 to check a cold map, then request a flip. Cold packets are full
and ordered, so the selected chunk's expected bytes start at packet offset
`16 + 3*chunk + chunk.payload_offset`. Selection is admitted only while a
cold picture is pending and DF19=2. Selection copies up to 128 bytes into a
DTCM response buffer and pads its lower half with $FF. The read IRQ performs
a direct indexed load from this buffer, without native AXI access or bounds
checks. The upper half always holds the fixed preflight pattern, initialized
before MPE bus takeover. MPE replies preload data before enabling output;
other cartridge modes retain upstream GPIO operations.
The C64 tests all 128 pattern bytes before enabling its normal IRQ/grants;
a mismatch reports F1 with address/expected/read and never activates a picture.
The C64 compares all 24,392 picture bytes using
its own RAM reads and stable addressed IO1 reads. A differing expected read
gets two retries. Persistent disagreement records F0 with address/expected/
actual and enters local diagnostics without activating or acknowledging it.
The client also records two consecutive RAM reads followed by two cartridge reads
with ordinary IRQs disabled. The F0 repeat line is evidence only; it neither
repairs the failed byte nor changes the original acceptance decision.
After every chunk passes, the C64 writes its sequence to DF8C. Both maps
require this once; subsequent partial updates retain MCU write/readback only.

Firmware accepts the matching ACK only in the finished state and, for a cold
map, after DF8C confirmation. ACK clears the expected pointer and lower response window before the
producer may reuse the packet. Premature
ACK reports E5. ED bounds missing completion at 600 observed raster wraps;
E8 bounds missing ACK retirement. GPIO input words are masked to eight bits.

Regular MPE register reads release the data pins at the configured falling
edge before storage polling. The GPIO-order test checks that sequence.
Other cartridge handlers retain their upstream implementations.

A variable-length picture packet contains:

1. Thirteen bytes: target picture (0/1), video standard (0 PAL/1 NTSC),
   initial X, and ten initial raster colors.
2. Zero or more records: one-byte chunk ID, a little-endian 16-bit mask, then
   the selected groups of eight bytes in ascending mask-bit order. A final
   short group uses the remaining chunk bytes.
3. An `$FF` terminator.

The generated immutable table divides 20,296 live picture bytes and 4,096
relocated raster bytes into 241 owned chunks of at most 128 bytes. IDs must
be strictly increasing and in range; masks must be nonzero and contain no
bits beyond the chunk. Chunk destinations cannot be supplied by the producer.
A cold target map requires every chunk with every valid bit set. The maximum
packet is 25,129 bytes, including all metadata; subsequent packets omit
unchanged groups. The producer retains both maps so differences are calculated
against the inactive map's actual contents, including older-frame catch-up.
Motion updates repack conservatively marked regions under the unchanged
raster plan. A full fit regenerates both relocated raster bodies. A picture
identical to the displayed map after quantization is skipped entirely.

The producer freezes the packet until the matching post-flip ACK. Both
firmware and C64 reject an upload targeting the displayed picture. Firmware
also rejects malformed records before any DMA. The native ABI rejects mixed
updater/module generations.

The permanent receiver occupies $5000–$5BFF, with IRQ bridges at $C000 and
timing constants in the bridge's $C200–$C3FF tail. Cold address tables occupy
$81E0–$83DF; counts/diagnostic fields $85E0–$87DF; startup text $89E0–$8BDF.
These spans are checked against both complete picture maps. Unused screen
cells alone are not sufficient to establish safety: bottom screen pages
also contain relocated sprites. Installation copies all resident code/data
before game picture traffic begins.
Raster bodies live at $1000 and $9000, using the shared Prism+ double-layout
map. No picture data lives under I/O. The former $4600 page helper and
$AF00 checked-page buffer are unused in the shipped client. The VICE test
uses $AF00 as a fixed scratch address solely for its REU CPU hold.
Header and active-header storage stay separate, so storage resume cannot
activate a partially uploaded picture. The generated raster initializes X.

The activation gate accepts raster bit 8 set (line 256 and later), or an
early top-border line below 32. The setup and interrupt epilogue must finish
before the line-45 bootstrap. Both switch directions and the first displayed
pictures are checked by the timing regression.

Raster IRQs service input after each short DMA grant. Foreground sound
polls serve each observed display-frame tick, with IRQs enabled. SID uses a
sequence lock. Firmware queues 31 input records and drops stale picture
generations; the adapter retires a completed picture before dispatching its
input. Sparse groups, full-fit quality and the Prism+ generator are unchanged.

### Local startup diagnostics and timing snapshot

ABI 8 provides `metric(kind, microseconds)` and `diagnostic()` platform
callbacks alongside the receiver/firmware handshake.
The adapter measures game/picture-generating steps and subtracts measured
Prism conversion and file-call durations. Idle pump calls do not overwrite
the game reading. Prism records packet-producing conversions. File records
individual operations, including startup, cache and storage handoffs.
TIM2 measurements include normal bus interrupt overhead.

The picture ACK IRQ records the upload's elapsed microseconds and a ready
flag. Foreground consumes that flag once, updates last/max/counts and publishes
the legacy DF40 duration; maximum calculations and byte splitting are kept
out of the ACK IRQ. Upload spans submission through post-flip ACK, including
border waits and any cold C64 comparison. `diagnostic()` runs before any new
pump work, including before engine preparation. After DF8E=1 it waits only
for inactive DMA and idle storage, copies the snapshot, then publishes DF8D=1.
It can pause with a pending unacknowledged picture. All later calls return paused.

The C64's F1 path and NMI/RESTORE path enter local diagnostics immediately;
neither waits for DF8D or a completed picture. Errors use the same path.
F1 excludes PB4 grounds already present in the unselected-row mouse sample,
so holding the port-1 left mouse button does not invoke diagnostics.
NMI saves the interrupted PC from the hardware stack. The client snapshots
stage, CPU port/DDR, VIC registers, CIA2 bank registers, DF00–1F and error
detail, then restores native text mode with both VIC bank bits set to outputs.
Stage progresses through RAM, host request, loading, upload, verification,
flip and game. Raw control bytes are read sequentially, not atomically.
Page 1 displays the startup state; key 2 permits the frozen timing page only
when DF8D=1; key 1 returns to the saved startup state. Error detail is kept
outside decimal-conversion scratch. Neither page resumes the game. Menu exits.

NMI entry bypasses the regular IRQ mask but cannot recover a CPU that is
physically held forever or resident code that has itself been corrupted.

Snapshot order: game last/max, Prism last/max, upload last/max, file last/max,
completed pictures, DMA grants, late cycles, readback retries, deadline windows,
last encoded packet bytes. The first eight fields are whole milliseconds
(microseconds / 1000); six remaining fields are unscaled counters/bytes.
The text screen prints all u32 values in ten decimal digits. These individual
last/max operations are not a matched frame-time sum or average FPS metric.

Before the first Prism+ packet, preparation uses text at $0400, a status line
at $04A0 and sprite zero at $0340. Loading updates use a sequence lock; the
receiver stages text/coordinates and only publishes a consistent snapshot.
No Prism+ fit or picture upload is made while the engine checks data and loads
scripts. Storage uses a synchronized DMA hold in this phase,
keeping the VIC text display enabled. Once a Prism+ packet is submitted,
$DF16 is latched before $DF05 is published, enabling the frame-end protocol
even during the first upload. A grant before that first picture is activated
leaves the text display enabled. Already verified cache reads bypass storage
holds; misses still verify every decoded block before using it.

Read-only game package misses use the READING state instead: publish the
state to exclude new DMA grants, wait for any already active picture grant
to release, then enable the existing SD polling deadline. Ordinary bus IRQs,
input and the C64 RAM raster continue throughout receive and CRC checking.
No DF07 request or DEN/sprite blank occurs. The state returns to IDLE after
SD polling ends; a timeout still latches E9 with its polling stage. An active
picture that never releases gives EA stage 7. Loading uses the held path.
This is safe only for reads: the driver's transmit loop masks interrupts.
All save/restore and other filesystem operations keep the held path below.

For held game-mode storage, firmware posts $DF07=1 and waits for $DF15=1 from the C64
frame-end routine. The C64 blanks DEN and sprites when a Prism+ picture is
active. The normal bus IRQ observes a CPU read following a write (or a
VIC-denied read), then installs the acquisition handler. A fresh early,
BA-high interrupt asserts /DMA during phi2-low. Three settling cycles precede
disabling the bus IRQ and granting the foreground filesystem call.
Resume waits for a fresh CC4 boundary, then a separate early IRQ releases
/DMA at phi2-low before reinstating the normal handler. Initial EF3 takeover
uses the same acquisition and settling sequence. Before resuming the CPU,
firmware clears $DF07.
The receiver waits for a border and rearms the first raster IRQ using the active
header, then writes $DF15=0. Firmware waits for this explicit acknowledgement
before returning to the engine. A new request is legal immediately after
that acknowledgement, preventing overlap with the previous release. Handoff failure also
clears the request before releasing the CPU.

TIM2 provides an independent 1 MHz clock; the C64 bus handler continually
repurposes DWT, so DWT is not the game clock. Every runtime filesystem call
enables a two-second software deadline in the SD driver's polling loops.
Unlike SysTick-based waits, it also works while transmit polling masks IRQs.
Expiry resets SDMMC2, marks storage unavailable and returns failure; the
foreground resumes the C64 and latches E9 with the polling stage. Later
generic game errors cannot replace that first diagnostic. Ordinary non-MPE
operations leave the deadline disabled. Short transfers cannot report success.

Bus handoffs have a separate 100 ms deadline (EA), including the fresh-CC4
wait and the C64 release acknowledgement (stage 6). Failure restores the
regular handler and releases /DMA before parking
the engine. A physically absent clock or broken bus cannot display a message
until the clock/bus works again. Physical timing remains an acceptance gate.

## Verification boundaries

- ARM builds/link maps establish placement and size, not hardware performance.
- Engine integration runs actual game, package and firmware DMA/ACK code with
  substituted RAM/GPIO/clock. It covers the tested route and save recovery.
- DMA tests independently reconstruct each owned picture byte, protect the
  active map, and exercise readback recovery, deadlines, BA denial, wrap,
  late-cycle admission, fresh-IRQ release and snapshot gates.
- C64 functional tests execute receiver instructions with deterministic IRQs,
  compare both cold maps, inject F0 before activation, and exercise local
  F1/RESTORE entry, NMI stack/PC capture and page switching.
- VICE runs real raster and frame-end code with equal-cycle register substitutes.
  Firmware traces populate inactive memory; REU transfers hold the CPU while
  VIC keeps running. Continuous active-picture comparisons, mouse/SID work,
  border return margin, both real C64 cold comparisons and a full-deadline
  stress run must pass in PAL/NTSC. The expected-byte window uses $4B00 RAM
  substituted at the same instruction-cycle cost.
- Storage-flow tests include deliberate display blanking, raster restart and
  startup-register and timing-screen pixel checks with synthetic values.
- No test emulates KFF2 electrical edges, MCU execution or real SD latency.
  Current physical observations and remaining checks are recorded in
  [HARDWARE-TEST.md](HARDWARE-TEST.md).

### Storage DMA edges

SD requests also wait for a following CPU read and a fresh early IRQ. The
hold settles for three cycles before SD disables bus servicing. Resume uses
a separate early IRQ and restores the ordinary handler after releasing the
hold at COMP2. The first capability-loop takeover enters through this same
request path. Upstream REU and other cartridge modes are unchanged.

### Picture activation

Warm flips change only the active bank, raster body and initial colors, as in
the working TeensyROM+ client. They rely on the timed raster having completed
its own reset. Full VIC/sprite/IRQ activation remains for cold start and
resuming held filesystem operations. Both paths are exercised in PAL/NTSC,
with worst-case modeled grant duration, SID writes and mouse deltas. The
1.4 ms budget requires return before the line-45 bootstrap; the stress
fixture returns by line 30; the added 250 us title stress returns by line 34. Delayed physical release can still exceed that
model, so this does not establish electrical timing acceptance.

### Sound scheduling and return counter

Sound-register writes no longer run in frame_end. It still advances the frame
tick, samples input, flips completed pictures and handles held storage. A
foreground sound_poll serves each observed frame tick once using the same
SID shadow/seqlock and gate-trigger routine, with raster IRQs enabled. Polls
cover main, DMA/flip/ACK waits, and cold-check chunks/every 16 checked bytes.
The raster can interrupt a sound copy without sharing its shadow buffer.

Before frame_end returns, the client excludes loading and raster bit 8, then
counts low raster lines 43 or later in a local 16-bit counter and saves the
latest line byte. The startup diagnostic shows both values in hexadecimal as
LATE RASTER and LAST. The counter wraps and resets at launch. It does not
change the native ABI or the fourteen existing MCU timing metrics. It is a
diagnostic, not a display-recovery loop.

## SQ3 in firmware 2.P22

KFP1 game identity `SQ3` uses the existing ABI 8, profile 0 memory layout and
P20 picture/input transport. Its virtual content path is `/MPE/SQ3.SCI`.
Writes are limited to `/VMS/SCI0VM/SAVES/` while SQ3 is mounted; Monkey keeps
its separate save directory. Filesystem operation 8 returns free 512-byte
sectors as a nonnegative signed value, saturated at INT32_MAX, or -1 on
failure. The SCI adapter translates this into VmFsRequest.extra for the
original SaveGame space check. No transport timing changes are required.

## Doom bitmap extension in firmware 2.P23

The combined 2.P25 firmware includes this extension and P24's checked
compressed KFP1 v2 reader. The separate P24 compression firmware does not
advertise the bitmap capability. Doom output remains KFP1 v1; Monkey and
SQ3 may use either v1 or v2 with P25. The game packer checks these targets.

$DF17 bit 0 advertises conventional bitmap support. Doom requires this bit
in addition to ABI 8 and P20 protocol. Packet byte 1 is $80 for PAL or $81
for NTSC; byte 0 selects the inactive map and bytes 2–12 must be zero.
Once the first picture is acknowledged, a session cannot switch between
Prism and bitmap formats. The existing Prism packet format is unchanged.

Bitmap data consists of 8,000 bitmap bytes followed by 1,000 screen bytes.
Chunk IDs 0–62 cover the bitmap in 128-byte chunks (last: 64 bytes); IDs
63–70 cover screen RAM (last: 104 bytes). The existing 16-bit mask selects
8-byte groups within each chunk, with ascending IDs and $FF termination.
Cold maps require all 71 chunks and all 9,000 bytes; maximum packet size
is 9,227 bytes. Expected-byte reads and cold C64 confirmation use these
same 71 chunks. Headers, queue ownership, readback and ACK gates remain.

Map 0 uses bitmap $6000 and screen $4400 (VIC bank $4000, $D018=$18).
Map 1 uses bitmap $A000 and screen $8C00 (VIC bank $8000, $D018=$38).
Color RAM is initialized to 15; background is 0; $D011=$3B, $D016=$18;
sprites are disabled. Neither map writes receiver code or the active image.
Doom requests checked DMA grants from its main loop at any raster line,
retaining 640-byte queues and the 1,400-microsecond deadline. Input and
sound run in the line-250 IRQ; selector changes wait until raster 250+
or below 8. Storage holds leave the static bitmap visible. No Prism
raster code, sprite transfer or per-line palette work runs in Doom.
