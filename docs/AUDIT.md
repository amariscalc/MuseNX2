# Review of the code

Done by the project itself, with tools and by reading. It is not an external audit, and none of it was done on a console.

## 0.9.1

What was asked is why the character did not move its joints: [what was found](ANIMATION.md#what-was-wrong-in-090). Found besides, by the new tests and by looking:

| | What | Now |
| --- | --- | --- |
| Medium | How far a sprint took the body was measured on the heel, which leaves the floor first: it said 3.8 legs where it is 6.4 | On the toes, and a test compares both |
| Medium | A character went sideways through the sofa to its seat | It goes in between the sofa and the table |
| Low | Feet stayed behind when it stopped | It steps back under itself |

What this version opens, and how it is closed: movements that somebody else made (`.vrma`, `.glb`) are read by the same reader as the models, with limits, and are in the fuzzer, with their skeletons.

Run for 0.9.1, all on a computer: 880 checks of the parts, also under AddressSanitizer, UndefinedBehaviorSanitizer and ThreadSanitizer, with no warning; 88 of interoperability against a mock server; 3,000 random calls against Meta's own client with no difference; 930 thousand broken inputs in four minutes; 60 rooms left with every picture of the decoder given back; and seven minutes of random use, with its memory at 280 MB.

## 0.9.0

Found by the new tests, before anybody had it:

| | What | Now |
| --- | --- | --- |
| Medium | An alarm that rang out of the full screen could neither be seen nor stopped | It is over any screen, and any button stops it |
| Low | A place that something of its owner's had closed in was still chosen by the character | What cannot be reached is not asked for |
| Low | The creator lost what was not saved if the console went off | A draft every four seconds |

What this version opens, and how it is closed: a room, a thing or a character that somebody else made is read with limits on its size, on its points and on its names (`world.cpp`, `gltf.cpp`), and all of those readers are in the fuzzer. A `.gltf` cannot name a file out of its folder. The chat is kept encrypted.

Run for 0.9.0, all on a computer: 771 checks of the parts, also under AddressSanitizer and UndefinedBehaviorSanitizer; 88 of interoperability, with whole conversations and chats against a mock server; 3,000 random calls against Meta's own client with no difference; 1.57 million broken inputs in five minutes; 60 rooms left with every picture of the decoder given back; and ten minutes of random use, whose memory settled at 365 MB. ThreadSanitizer gives one warning: cJSON writes where its last error was in a variable that all threads share, and MuseNX2 never reads it.

## 0.8.0

| | What | Since | Now |
| --- | --- | --- | --- |
| **High** | With Muse asleep (502), the request that wakes it was cancelled by the link that had just fallen | 0.2.0 | Sent before, in a thread of its own, and waited for |
| Medium | The time limit of the way out used SDL's clock, which begins again when SDL is closed | 0.7.2 | The system's own |
| Medium | SDL's audio waited for the console's speaker with no limit | 0.1.0 | 20 ms (`tools/patches`) |
| Low | The look of Muse was downloaded whole each time | 0.4.0 | `If-None-Match`; only what has changed |

## 0.7.0

| | What | Since | Now |
| --- | --- | --- | --- |
| Medium | A reply longer than 20 seconds of buffer, all at once after a stop of the network, ended the call | 0.3.0 | It waits for its place |
| Low | The microphone stayed open with push-to-talk while nobody held the button; what it heard was thrown away | 0.3.0 | It is closed |
| Low | The report said that libounce cannot notify, after the documents had been corrected | 0.6.0 | Corrected |
| Low | Big pictures were decoded in the thread that draws | 0.4.0 | In their own |

## What 0.6.0 found and corrected

| | What | Since | Effect | Now |
| --- | --- | --- | --- | --- |
| **High** | The sound's thread went on reading a room's video after it had been let go | 0.1.0 | Memory already freed was read when changing rooms: a sudden close was possible | The player tells the sound to let go before it disappears. Tested under ThreadSanitizer and AddressSanitizer |
| **High** | A token refresh wrote back a copy of the vault that was some seconds old | 0.2.0 | *Forget pairing* during a refresh could bring the pairing back; a bridge code typed meanwhile could be lost | The vault changes in one piece (`Vault::change`), and what comes back only counts if the pairing is still the same |
| Medium | The console's card does not replace a file: the vault was deleted and then renamed | 0.2.0 | A cut in between lost the pairing | The whole new file is found and used at the next start |
| Medium | A call spent its tries while there was no network | 0.3.0 | A Wi-Fi that went away for some seconds ended the conversation | It waits for the network, up to a minute, and goes on in the same thread |
| Low | A firmware variant burnt an eFuse at its first start | 0.5.0 | It could not be undone | Removed |
| Low | The documents said that libounce cannot notify | 0.2.0 | The console's own radio was never tried | Corrected, and written: [BLUETOOTH.md](BLUETOOTH.md) |

## How

| | |
| --- | --- |
| ThreadSanitizer | The project's tests and the interoperability ones, with whole conversations and lost calls. One warning is left, in the test program itself, which changes its routes with a thread begun |
| AddressSanitizer and UndefinedBehaviorSanitizer | The project's tests |
| Fuzzing | `make -f Makefile.host fuzz`: packs, rooms, things, ZIP, settings, pictures, envelopes and voice messages. 1.6 million broken inputs in five minutes, with no failure |
| Long and broken conversations | `tests/interop.py`: a call cut twelve times goes on in the same conversation; `link-probe soak`: half an hour of random use |
| cppcheck | Whole code. What it said that was worth it has been changed |
| By hand | Threads and their mutexes, files that are replaced, secrets in the log, what listens in the network, what can be left half done |

## What is as it was, on purpose

- The vault is tied to the console's serial number, with the limits that [SECURITY.md](SECURITY.md) tells.
- The pairing of community devices cannot stop an active man in the middle: Meta's SDK says so. Use a bridge of your own.
- No figure of speed comes from a console: [PERFORMANCE.md](PERFORMANCE.md).
