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

## Running a child at crank angles

Call `Operation_EngineScheduleAngles` (ID `40013`) from the foreground loop with
one `EnginePosition` input. It returns no values. The timer runs the same child
once at each listed crank angle. The child must have no unbound inputs or
outputs. Use a package to bind sensor readings to variables and keep the work
short enough to run in the timer interrupt.

After the instruction header, write the following in order.

1. `float Delay` in seconds after each angle. The default is `0.0f`.
2. `float AngularDeviation` in crank degrees. The default is `0.0f`.
3. `uint32_t Count`, the number of angles.
4. `Count` float crank angles in degrees, in any order.
5. One complete child instruction, including its header.

Both floats must be finite and nonnegative. The count must be nonzero.
The first three fields make up the 12-byte `Operation_EngineScheduleAnglesConfig`.

For example, with angles `{0, 180, 360, 540}` and `Delay = 0.003f`, the child runs
3 ms after each of the four angles in a 720° sequential cycle. In 360° crank-only
mode the list folds to two calls per revolution at 0° and 180°, each with the
same delay. Angles wrap modulo 720°. Duplicate entries modulo 720° are invalid.

Each fresh position predicts a new deadline for each angle. With
`AngularDeviation = 1.0f`, the scheduler keeps a pending deadline until the
prediction shifts by more than one degree at the current engine speed.
Small changes accumulate against the scheduled deadline. Zero allows any
change of at least one timer tick. A delay already in progress stays fixed.

The scheduler keeps one pending sample per angle, so choose a delay
shorter than the interval between successive occurrences of the same angle and
supply fresh positions before it recurs. Loss of sync cancels pending samples.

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

In both `EngineMain` and `ExpanderMain`, a tune can use a platform communication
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
