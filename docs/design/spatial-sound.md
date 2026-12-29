# Sound with a place: OpenAL Soft or our own mixing

Status 2026-12-28: the library may come in (decision S169). All five steps are built (#1979, #1878, #1879, #1880; how: [`sound.md`](sound.md) "Places", "The library", "More speakers" and "Rooms").
All of it is **Remake only**; Classic keeps its four stereo voices on the default device. Sections 1 and 2 are the check that came before the decision.

The wish: in the battles a shot is heard where it happens; with headphones also around the head; 5.1 and 7.1 speakers; rooms that sound like rooms.

## In short

- **Library: OpenAL Soft 1.25.2, no reason against it found**, if we build it small: without its own access to the sound card, without its setting files,
  without its old EAX part. It then takes in nothing but samples and numbers from our program.
- **Our own mixing** can do left/right, distance, more speakers and a plain room. It cannot do good sound around the head for headphones; that needs
  measured data of a head and a fast filter, which is what the library brings. Its rooms are also better than what we would write.
- **Recommendation:** OpenAL Soft, in steps. The first step (each effect knows its place, left/right and distance) needs no library, is needed either
  way, and stays as the fallback.

What the player should expect: a battle here is seen from above and one ship acts at a time, and the view jumps to what happens. So most sounds lie
between left and right in front of the player; little is ever "behind". The effects are 8 bit and mostly 22,050 samples a second, so nothing above 11 kHz
is in them, and the ear uses much of that treble to tell front from back and up from down. The gain is a wider, clearer battle, not a cinema.

## 1. The library

### Who looks after it

| Question | Finding |
|---|---|
| Newest version | 1.25.2 of 2026-05-12; before it 1.25.1 (2026-01-20), 1.25.0 (2025-12-22), 1.24.3 (2025-03-30) [1] |
| Activity | 949 changes from 2025-12-28 to 2026-12-27, the last one the day before this check; 713 since 1.25.2 [2] |
| By whom | since 2007; 921 of those 949 changes are by one person. **The weak point:** if that person stops, others have to take over. Debian and Fedora ship it and would notice [2] [3] [4] |
| Tests | no fuzzing project at OSS-Fuzz found under its name [5] |
| Trouble with compilers | open reports: Clang 14 to 17 do not compile it (#1235), CMake 4.5 with Ninja and C++ modules fails (#1339; vcpkg's recipe switches modules off) [6]. We promise Clang 17 or newer ([`../building.md`](../building.md)): to be tried |

### Known security notices

- The project has published no security notice on GitHub [7]. OSV has no entry for it under the two names asked, Debian's tracker lists none [8] [3].
- The word "openal" finds two entries in the NVD, neither about this library: CVE-2013-4099 (JOAL, a Java binding) and CVE-2026-120250 (another program) [9].
- **A false alarm to know about:** a Fedora notice of 2026-09-22 names openal-soft beside CVE-2026-64832, -70628, -70632, -75146 and -75147. The records of these
  five are all about FFmpeg; the notice covers FFmpeg and the packages built with it [4] [10].
- No notices does not mean no faults: they are repaired in the open as ordinary changes. Examples: a crash when loading ADPCM data (2026-01-06, #1221), overflows of the
  position in a source (2025-06-23), and since 1.25.2 two in the chorus effect (2026-12-27) [2]. We would use neither ADPCM nor chorus. An old report
  about a faulty write while reading a setting file (#297, 2019) is still open [6]; we would leave that reader out.

So nobody warns us: before each release its list of changes has to be read, as [`../release.md`](../release.md) asks for every library anyway.

### What it takes in

Read in the source of 1.25.2 [2], not tried in a running program.

| What | Where from | In our program |
|---|---|---|
| Setting files | `alsoft.ini` (user's folder, beside the program) or `alsoft.conf` (`/etc/openal`, XDG folders, home, beside the program), and the file named in `ALSOFT_CONF` | no switch to leave them out: a small patch. Otherwise a file made for another game changes ours, and faults appear on one PC only |
| Environment | about twenty `ALSOFT_...` names: devices, log file, version, traps for errors | the same patch |
| Head data (HRTF, `.mhr`) | the **current folder**, `openal/hrtf` in the data folders, and one set built in | only the built-in set: the same patch. The current folder can be one with files of strangers |
| Other libraries | those of the sound systems, loaded when it runs | none, when all its sound systems are switched off at build time |
| Network | no call found | - |
| Plugins | none | - |
| Sound files | none: it gets samples from the program and opens no WAV, OGG or the like | our own readers stay the only ones |
| EAX (old extension of another maker) | on by default on Windows | off (`ALSOFT_EAX=OFF`): code we do not need, and the name is a trademark |

**Files of strangers** (mods, campaigns) reach it only as samples that our reader has checked: length, rate, 1 or 2 channels, 8 bit or floating point. We never
use its compressed formats. Positions are worked out by us and are finite numbers inside the battlefield. Scripts get no access to it.

### How it would be built in

It has a mode without a sound card ("loopback", `ALC_SOFT_loopback`): the program asks for the next samples and gets the finished mix, in stereo, 5.1 or
7.1, with or without head data. That fits what the Remake's sound has now (branch of #1873 to #1882):

```
music, clicks, films -> SDL streams of the one device --+
                                                        +--> sum -> our limiter -> sound card
effects with a place -> OpenAL Soft (loopback) ---------+
```

- The device of the player's choice, moving to another one, the new connection on Linux, silence in the background and the limiter stay ours and work for both.
- The library is asked by the sound thread, before the limiter; its own limiter is off. Its source calls this function real-time safe and takes no
  lock there that waits. Our rule (no waiting, no allocation, no log in the sound thread) still has to be proven for the paths we use.
- Built is a stream of its own on our device instead of a call on the finished mix: the library always works at 48,000 samples a second, and SDL fits that to every sound card, also when the card changes.
  Before the library is set up anew the stream leaves the device, so nobody is in the callback.
- `GameSound` keeps choosing the voices.

**vcpkg:** port `openal-soft` 1.25.2 (port version 1) is in our baseline [11]. It does not fit as it is: it switches on WASAPI, DirectSound and a file writer (on Linux ALSA), has no
option for the setting files, leaves EAX on, and becomes a static library with our triplet. So a recipe of our own, as for Lua and Wuffs: shared library, no sound
systems, no EAX, no tools, no modules, built-in head data, our patch.

**Size:** the project's own 64 bit DLL has 3.8 MB unpacked, with all sound systems and EAX [1]; ours has 1.4 MB (MSVC). The head data are 160 KB of it.

### Licence

The library is under the GNU Library GPL **version 2 or any later version**; parts are BSD-3-Clause and MIT [2] [11]. We take it under LGPL 2.1: its section 6 b
names the shared library as a way, which version 2.0 does not [12].

| Duty (LGPL 2.1, section 6) | What we do |
|---|---|
| A file the user can exchange | `OpenAL32.dll` beside the program, `usr/lib/libopenal.so.1` in the AppImage. Loaded by its full path when it is first needed. No check of its hash, no signature that refuses another one |
| A notice and the licence text | a line in `THIRD_PARTY_NOTICES.md`, the texts in `licenses/`; where the program shows its copyright notices, that of the library too |
| The source of exactly this library | the archive of the version, our patch and our recipe offered **at the same place as the packages**, for every release |
| Changes marked | the patch says what was changed and when |
| Changing it for own use and reverse engineering to debug that must be allowed | the AGPL allows it. **Every commercial licence has to allow it too**, and the buyer has the same duties: a sentence in `COMMERCIAL.md` |

- **Windows:** setup and portable package get the DLL as one more file.
- **Linux:** an AppImage can be unpacked (`--appimage-extract`), the file exchanged, and the program started from there; a page has to say so. A plain archive needs nothing more.
- **macOS** (compiled only, no packages): a `.dylib` in the bundle; after an exchange the user has to sign the bundle again. To be settled when there are packages.
- Never linked statically: a buyer of a commercial licence would then have to give out object files.

## 2. Without a new library

SDL3 itself has no places in space: volume per stream, an order of channels, a callback on the mix. It puts stereo on the two front speakers of 5.1 and leaves
the others silent (read in its converter) [13]. The rest would be our own code in the same callback.

| | Our own mixing | OpenAL Soft |
|---|---|---|
| Left/right, distance | good; for two speakers hardly a difference to be expected | good |
| Moving sound (a missile) | good, with small steps smoothed | good, ready made |
| 5.1, 7.1 | good: volume shared between the two nearest speakers | good, also a smoother way over all speakers |
| Headphones | a little: the far ear later and duller. Stays mostly inside the head | **around the head**, from measurements of an artificial head [2]; how well differs from person to person |
| Rooms | a plain echo tail; metallic if made badly, long to tune | **many adjustable rooms**, soft change between them |
| Music over all speakers | a soft copy to the rear, simple | also a ready stereo widening |
| Deep bass speaker | simple | a special effect sends to it |
| New code of ours (guess) | place and distance some 200 lines; speakers 200; room 300 and much listening; headphones 200 for the weak kind | place 200 (the same); joining the library 500; recipe, packages, licence work |
| Lasting work | our own faults | watching the library, a new version every few months |

These judgements on quality come from the methods used, not from listening: nothing was built or heard.

Other libraries looked at: **SDL_mixer** 3.2.6 (zlib licence, in our baseline) has places with left/right and more speakers, but no head data and no
rooms, and its makers point to OpenAL for more [14]: it saves us only the easy part. **Steam Audio** 4.8.1 (Apache-2.0) is made for 3D worlds with walls; its packages are
50 to 240 MB [15].

**Only with OpenAL Soft** (or with much work of our own): convincing headphones, and good rooms.

## 3. The plan

Each step is complete by itself, has settings in English and German, and is off in Classic by a test.

| Step | What the player gets | Library | Issue |
|---|---|---|---|
| 1. Places | Shots, hits, blasts and engines come from where they are on the screen, those outside the view from its edge and quieter. Setting "Sound from its place": on/off | no | #1878 |
| 2. The library comes in | Nothing new to hear: the same places, worked out by it. Without its file step 1 goes on | yes | #1878 |
| 3. Headphones | With `speakers = headphones`: around the head | yes | #1878 |
| 4. Speakers | 5.1 and 7.1, bass for blasts, music softly to the rear if wanted | yes | #1879 |
| 5. Rooms | Bridge, council hall, planet: off, subtle, full | yes | #1880 |

If the answer is "no library", steps 1, 4 and a plain 5 are possible, step 3 only in the weak kind.

### How places work

- The battle's pictures already know who fires at whom and where the view stands; the place goes into the order of the sound. **Nothing goes back into the
  rules:** the calculation of a battle stays bit for bit the same, whatever the sound does.
- The battlefield lies **in front of** the listener, not around: a ship at the lower edge must not sound from behind. What is outside the view goes to
  the side, and only far away a little to the back.
- About half of the 68 effects are stereo and become mono when they get a place. Clicks, boxes, music and films never get one.
- Ground combat: left and right over the width of the screen.
- A wider window shows more of the field: the place counts from the middle of what is shown.

### To be decided

1. By ear: how wide left and right are, how much quieter the distance makes a sound, how strong the rooms are.
2. The defaults. Today: places on in the Remake with a mild width, as many speakers as the device says, headphones, music from behind and rooms only when chosen.

### To be proven

| What | How it was planned |
|---|---|
| Classic is untouched | its stream stays bit for bit the same; the library is never even loaded; no order of Classic has a place |
| Nothing is heard on the test PC | the loopback mode gives samples into memory; tests compare left and right, the channels and the end of the echo |
| The sound thread never waits | test with a count of allocations inside the callback; thread sanitizer on Linux; time for 32 voices with room and headphones against the length of one call |
| Setting files, environment and `.mhr` files change nothing | test with such files and names set |
| Missing, wrong or exchanged library | without the file: step 1 and one line in the log; with a rebuilt one: it plays |
| Nothing jumps or clicks | changes of place, room and device while something plays, in recorded samples |
| Stereo effects survive as mono | the loss of loudness of each, on the PC with the player's data |
| It compiles | MSVC, GCC and Clang of our build machines, sanitizers included |

Proven for steps 2 and 3 (2026-12-28; tests `spatial*`, `game sound*`, `sound output*`, `sound thread*`, nothing was heard):

| What | Result |
|---|---|
| Classic | gets no place, never loads the library (counted, with the real ways to a device on a silent driver) |
| The sound thread | the mix of 32 sounds asks for no memory (counted, on Linux also inside the library). Not run: the thread sanitizer, because the library is built without it and it would report the library's own hand-overs. Instead 4,000 random orders while another thread takes samples, also with the memory sanitizer |
| Time for 10 ms of sound, on the owner's PC while it was building | two speakers: 32 sounds 0.27 ms, one 0.02 ms. Headphones: 32 sounds 0.9 ms, one 0.13 ms, none 0.09 ms. Loading and starting 4 to 8 ms, changing 0.3 to 2.5 ms |
| Setting files, environment, `.mhr` files | change nothing. The same test with the library **without** our patch: silent with the foreign head data, left and right swapped, and it wrote its log file |
| Missing, wrong or exchanged library | no file, an empty one, ours cut off at four places, a text, a folder, another library: step 1 goes on. On Linux a file that is cut off would end the program (bus error in the system's loader), so its parts are counted before it is loaded. A build with other patches plays |
| Nothing cracks | a change of the way to listen, of the volume and a stop while a tone plays: no step larger than four times the steepest of the tone itself |
| Two speakers sound as in step 1 | both sides within 0.03 of `gains_at` for seven places |
| Stereo effects as mono | 31 of the 68 are stereo. The middle one loses 1.7 dB, eight lose 3 to 4.6 dB, none more. This is the same in step 1 |

Proven for step 4 (2026-12-28; tests `surround*`, nothing was heard):

| What | Result |
|---|---|
| Which speaker gets what | read from what a card with 6 and with 8 channels would get (SDL's driver that writes a file), and from the library alone |
| Fewer speakers than wished | a card with two channels gets the same samples as without the wish |
| Another default device on Linux | with a made-up name for the default: opened anew, with the number of speakers it has. Not tried with a real one |
| The speakers change | 5.1, 7.1, headphones, two speakers, no places, another device, a new connection: music and a blast go on |
| Nothing cracks | the same changes while two tones play |
| The sound thread | the mix of 32 sounds, half of them blasts, and the music from behind ask for no memory |
| Time for 10 ms of sound | on the owner's PC while it was building: 5.1 and 7.1 alike, 32 blasts 0.37 ms, one 0.06 ms, none 0.05 ms |

Proven for step 5 (2026-12-28; tests `rooms*`, nothing was heard):

| What | Result |
|---|---|
| Each room | measured after the end of a noise with two speakers, headphones, 5.1 and 7.1: a twentieth of a second later the echo in the hall is 19 dB below the noise, on the bridge 22, on a planet 25; half a second later 33, 68 and 47; after five seconds nothing is left. Subtle is 8 dB below full |
| The sound itself | a click reaches the card as loud as without a room; a sound that wants no echo has none; without the library everything as before |
| Nothing cracks | twelve changes of the room within half a second and within 20 ms while sounds begin, four ways to listen |
| The sound thread | the mix of 32 sounds in a room that changes asks for no memory |
| Time for 10 ms of sound | on the owner's PC while it was building, 32 sounds and two rooms that ring: two speakers 0.4 ms, headphones 1.1 ms, 5.1 and 7.1 0.6 ms; with none 0.13 to 0.25 ms |

### Risks

- One person keeps the library up. Step 1 stays as the fallback, so it can be taken out again without losing the places.
- Windows can put a spatial sound of its own (Windows Sonic, Dolby Atmos) on the headphones. By Microsoft's description ordinary stereo, which is what we give, goes to the ears as it is; nobody
  has checked it by ear. So the texts say (#2410): it may stay on; if a battle sounds hollow or far away, switch it off for this game. While it is on, Windows reports two channels, so 5.1 and 7.1
  are not offered. Surround effects of the sound card's own software should be off: they could work in the direction a second time.
- The patch has to be carried to every new version. It is small: one function that reads settings, one that reads the environment, one that looks for files. A second patch
  (two lines that new compilers refuse) goes when the project's next release has them.
- For rooms with headphones 1.25.2 has a wrong filter (#1350), a wrong direction of head data (#1359) and keeps the loudness of the old echo while the room changes (#1349). The project repaired all three on 2026-12-26 and
  -27. The first two are three changed lines and part of our build until its next version has them; the third is left out: every room has an echo of its own, whose loudness only changes when the player changes the setting; the old echo may keep its loudness then.

## Not checked

Nobody has listened. The licence part is our reading of the text.

## Sources (all read 2026-12-28)

1. Releases of OpenAL Soft: <https://github.com/kcat/openal-soft/releases>
2. Source and history, tag 1.25.2 and state of 2026-12-27: <https://github.com/kcat/openal-soft> (`alc/alconfig.cpp`, `core/helpers.cpp`, `core/hrtf.cpp`, `alc/alc.cpp`, `alc/alu.cpp`, `docs/hrtf.txt`, `COPYING`)
3. Debian: <https://security-tracker.debian.org/tracker/source-package/openal-soft>
4. Fedora notice 2026-040732b5dc, seen in the search result only: <https://linuxsecurity.com/advisories/fedora/fedora-45-openal-soft-2026-040732b5dc>
5. OSS-Fuzz, folder `projects/openal-soft` does not exist: <https://github.com/google/oss-fuzz/tree/master/projects>
6. Reports 297, 1235 and 1339: <https://github.com/kcat/openal-soft/issues>
7. <https://github.com/kcat/openal-soft/security/advisories>
8. OSV: <https://osv.dev/>
9. NVD: <https://nvd.nist.gov/>
10. CVE records: <https://www.cve.org/>
11. vcpkg at our baseline `bfef7b78`, `ports/openal-soft`: <https://github.com/microsoft/vcpkg>
12. LGPL 2.1: <https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html>
13. SDL 3.4, `src/audio/SDL_audio_channel_converters.h`: <https://github.com/libsdl-org/SDL>
14. SDL_mixer: <https://wiki.libsdl.org/SDL3_mixer/MIX_SetTrack3DPosition>, `src/SDL_mixer_spatialization.c`
15. Steam Audio: <https://github.com/ValveSoftware/steam-audio/releases>
