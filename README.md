# Link UDP Bridge

Joins an **Ableton Link** session and sends its tempo and beat to the local network as plain **OSC over UDP**. Any
program or device on the network (lighting, visuals, a microcontroller, a script) can then follow Link by listening
on one UDP port, without building Link in.

It **only follows** the session. It never changes the tempo or moves the beat, so it can't affect anyone's decks or set.

## Using It

1. Put the computer on the same network as the devices that will listen.
2. Turn on Link in your DJ or music software: in **rekordbox**, switch to **Performance** mode and turn on **LINK** at
   the top of the screen. Traktor, Serato (with Link on), Ableton Live and other Link apps work too.
3. Start the bridge:
   - **Windows:** double-click `link-udp-bridge-windows.exe`. If Windows asks, allow it on private networks.
   - **Mac:** open Terminal and run `./link-udp-bridge-mac`. The first time, macOS may block it because it isn't
     signed: right-click it in Finder, choose **Open**, then **Open** again.
4. The window shows `Link: 1 app, 124.00 BPM ...`. Leave it open while you play.

If your network blocks broadcasts, send to one device by its address: `link-udp-bridge --to 192.168.1.50`.

## The Message

OSC 1.0, sent by UDP broadcast to `255.255.255.255`, port **9101**, 20 times a second:

| Address | Types | Arguments |
|---|---|---|
| `/link/state` | `,iiddd` | protocol version (1), Link peers (other apps in the session), BPM, beat (quantum 4, at the bridge's time), the bridge's clock in seconds |

- Later versions only add arguments at the end.
- With 0 peers there is no session to follow (the bridge is alone).
- The bridge's clock isn't yours. To place the beat on your own clock, keep the smallest `(arrival time - bridge
  clock)` seen over the last few seconds as the offset: the network delays a packet, it never speeds it up, so the
  least-delayed packet gives an offset that Wi-Fi jitter doesn't move. Then the beat at your time `now` is
  `beat + (now - (bridge_clock + offset)) * bpm / 60`.

## Building

Needs CMake and a C++17 compiler.

```
git clone --recursive <this repository>
cmake -S link-udp-bridge -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

`build/fake_dj [BPM] [SECONDS]` is a stand-in Link peer for testing without DJ software. Windows and macOS builds are
made by GitHub Actions when a `v*` tag is pushed.

## Licence

GPL-2.0-or-later (see `LICENSE.md`), because it is built on [Ableton Link](https://github.com/Ableton/link), which is
GPL-2.0-or-later. Programs that only receive its UDP messages are separate programs.
