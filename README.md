# EFIGenie

An open source engine management. It uses a taskmanager and is coded in a
operation oriented architecture.

The target microcontroller at the moment are the cheap but powerful STM32 line of processors
but any microcontroller can be ported by creating just 4 services,
AnalogService, DigitalService, PwmService, TimerService that can be found in the https://github.com/FL0WL0W/EmbeddedIOServices 
repository. A large benefit to this architecture is that new sensors/abilities/features/etc. 
can be added very easily and can be chosen between the old and new through the configs. 
which means decoders can be changed, sensors added or removed, features added or removed. 
all without having to recompile. There are also some wrapper classes where things like 
two step rev limiters can be implemented or tri-step or even quad-step. still have a list of
things to complete but i am at a state where i am testing the ecu. At this point it has run an engine https://www.youtube.com/watch?v=jJOaTFBkKEE

## Features
* Customizable(size, limits, and axis) 3D Fuel and Ignition Maps (Speed Density, Alpha N)
* Customizable formulas for all engine parameters
* Cusotmizable inputs and outputs
* Unlimited cylinder sequential injection and ignition (Depends on hardware)
  * Stm32Devboard - 8 cylinder sequential fuel and ignition (10, 12, 14, 16 wasted spark/banked injection)
* Flexible Crank Cam Decoder
  * GM 24x (Cam + Crank, Crank Only, or Cam only)
  * Universal 1X decoder
  * Configurable Missing Tooth Decoder
  * --More to come
* Firmware features
  * Unit Tests to ensure everything works
  * Operation Architecture
  * Easily add new sensors

## Program format

`EFIGenieProgram` runs the same firmware for engine and expander programs.
Version 5 starts with an eight-byte processor definition. The reader checks
its marker, target, byte order and per-type alignment before reading the
format and length words. The CRC covers the processor definition too.
A uint32 phase mask follows the operation ID table, before
the first instruction. It is covered by Length and the configuration CRC.
Each root uses two bits, starting with the least significant pair. Bit zero
selects startup and bit one selects loop execution. Unused high pairs are
zero. The engine template uses mask 0x27 for shared inputs, startup latch
initialization and a gated loop. The latch and its condition are operations.

The loader accepts version 5 only. Recompile saved GUI projects with the
matching editor. Variable metadata after the executable CRC contains grouped
declarations and aliases compressed with gzip.

## Shared ignition outputs

Operation 40006 takes one output child for each physical ignition pin.
Its payload is a uint32 count, that many float TDC angles in strictly
increasing order from 0° up to but excluding 720°, and the output child.
The editor groups cylinders by pin and converts 720° to 0°. It rejects
conflicting polarity, high-impedance settings or duplicate angles for the
same coil. Rebuild tunes that used the old single-float payload.

In sequential mode the scheduler uses all angles. With crank sync alone,
angles 360° apart refer to the same spark. On a shared output a late
start can shorten dwell within the configured deviation. If the requested
spark cannot fit at minimum dwell, the scheduler advances to the next
eligible angle. Set dwell and deviation for the actual coil and available
interval. There is no separate calibrated discharge-time setting.

The timer implementation requires a foreground update between sparks to
schedule the next dwell. The eTPU implementation submits a finite queue
with one current pulse plus one revolution of following sparks per coil,
subject to the hardware compare range.

## Running a child at crank angles

Call `Operation_EngineScheduleAngles` (ID `40013`) from the foreground loop with
three inputs in order. The operation returns no values.

1. `EnginePosition position` supplies the captured position and speed.
2. `float angularOffset` shifts all targets in crank degrees. Positive values
   move the sample later in the cycle and negative values move it earlier.
3. `float delay` adds a nonnegative delay in seconds after each shifted angle.

Use zero for either unused offset. Nonfinite offsets, negative delays, delays
of 2³⁰ timer ticks or more, and loss of sync cancel pending angle samples.

After the instruction header, encode these fields in order.

1. `float AngularDeviation` in crank degrees, finite and nonnegative.
2. `uint32_t CountAndFlags`, with a nonzero angle count in bits 0–30.
3. Only when bit 31 is set, `float MaxInterval` in seconds.
4. One float per crank angle in degrees, in any order.
5. One complete child instruction, including its header.

Omit `MaxInterval` or set it to zero for angle-only sampling. A positive
interval must span at least one tick and fewer than 2³¹ ticks. It keeps the
same timer task sampling through stops and sync loss. If the first position
is unusable the task requests an immediate sample. Each sample restarts the
interval. An angle sample due at the timeout runs only once.

The timer runs the same child once per target. The child must have no unbound
inputs or outputs. Use a package to bind sensor readings to variables and
keep the work short enough to run in the timer interrupt.

For example, angles `{0, 180, 360, 540}` with an offset of 10° and a delay of
0.003 s run the child 3 ms after 10°, 190°, 370° and 550° in a 720° sequential
cycle. In 360° crank-only mode this folds to two calls per revolution at 10°
and 190°, each with the same delay. Angles wrap modulo 720°. Duplicate
entries modulo 720° are invalid.

Each fresh reading predicts a new crossing for each angle. With
`AngularDeviation = 1.0f`, the scheduler keeps a pending crossing until the
prediction shifts by more than one degree at the current engine speed.
Small changes accumulate against the scheduled crossing. Zero allows any
change of at least one timer tick. A delay change applies to future crossings
independently of angular tolerance. A delay already in progress stays fixed.

The scheduler keeps one pending sample per angle, so choose a delay shorter
than the interval between successive occurrences of the same angle and
supply fresh positions before it recurs.

## Diagnostic data handlers

`CommunicationHandler_OBD2PIDRequester` and `CommunicationHandler_OBD2PIDResponder`
use Service `0x01`/`0x41` and 8-bit PIDs. UDS Service `0x22`/`0x62` uses the separate
`CommunicationHandler_UDSDIDRequester` and `CommunicationHandler_UDSDIDResponder`
with 16-bit DIDs.

A diagnostic operation returns one value and takes no parameters. Bind the
responders to the same interpreter as the loaded tune. To map an already
validated root into both protocols, use a PID mirror.

```cpp
EFIGenie::CommunicationHandler_OBD2PIDResponder<&interpreter> pids(communicationService);
EFIGenie::CommunicationHandler_UDSDIDResponder<&interpreter> dids(communicationService);
pids.RegisterPID(0x0c, rpmRoot);
dids.RegisterOBD2PIDMirror(0xf4, &pids);
```

A request `22 F4 0C` executes the registered PID operation locally and returns
`62 F4 0C <payload>`. Mirrors include supported-PID bitmaps. Explicit DIDs take
precedence. Use `UnregisterOBD2PIDMirror(highByte)` to remove a mirror. Keep
the loaded tune and mirrored responders alive through their registrations.

An `EFIGenieProgram` tune can use a platform communication
service or register an ISO-TP channel with instruction 20033. Create the PID
responder (40011) or DID responder (40012) with its own ID and the communication
service ID. Then register each reader with 40009 or 40010, specifying the
responder ID before the diagnostic identifier and child instruction.

Setup runs once per tune in configuration order. Service IDs are scoped by
type. The runtime processes queued requests in `Loop()`. Stopping the tune
discards pending requests and removes its responders. Platform services
registered through `Services::Registry->RegisterPlatform<ICommunicationService>(id, service)`
remain available across reloads.

The DID responder accepts framed requests containing one or more DIDs, returning
one combined positive response or a negative response if any requested value is
unavailable. Malformed frames return `7F 22 13`; unavailable values return
`7F 22 31`. The DID requester requests and parses one DID per transaction because
multi-DID response payload lengths require application-specific definitions.

## Building
After trying with a few different toolchains the tool chain that seemed to work the best is GCC/G++9.

* Ubuntu 20.04
* GCC/G++9
* CMake

VSCode Extensions:
* C/C++
* CMake
* CMake Tools
* Cortex-Debug
* GoogleTest Adapter

```
sudo apt-get install cmake gcc g++ gdb
```

### Building the Tests
Make 

## TODO List
* *Idle Control
* After Start Enrichment (Add Engine Time Since Started, AE can be configured in GUI with that variable available)
* Customizable(size and seperations) FuelTrim Predictive Multi Channel Historic Table
* Fuel Trim (Wideband/Pid and Narrowband | predictive based on TPS or MAP)
* Transmission Control (Paddle shift transmission solenoid)
* Transmission Control (line pressure control)
* Transmission Control (automatic gear shifts)
* OBD2

> *High Priority
