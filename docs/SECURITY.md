# What MuseNX2 keeps, and how it is protected

## What is kept

| Data | File, in `/switch/MuseNX2/` | Protection |
| --- | --- | --- |
| SDK token, Muse's access and refresh tokens, this device's id, the bridge's code | `vault.bin` | Encrypted, as below |
| What is written in the chat, and what Muse says in it and in a call | `chat.bin` | Encrypted as the vault, with a salt of its own. It goes with the pairing, one conversation at a time from the list, or all with *Settings › Conversation › Keep the chat* off. Muse keeps its own copy: deleting it here does not delete it there |
| Alarms, notes and timers | `agenda.json` | None: do not write secrets in a note |
| Settings, favourites, last room, profiles | `config.ini`, `profiles/` | None: nothing in it is secret |
| Log and reports | `musenx2.log`, `diagnostics.txt`, `diagnostics.json` | No tokens, no words, no sound. The local address and the device's id are hidden in the reports unless you say otherwise, each time, in Settings |
| Your Muse's look | `avatars/muse/` | None: it is a picture and videos. It goes when you forget the pairing |
| Rooms and scenes | `rooms/` | None |
| How the last start ended | `start.txt`, `musenx2.log.previous`, `diagnostics.partial.txt` | None: the name of a step, and the same as the log |
| The town whose weather is shown, if you wrote one | `config.ini` | None: `place`, and its position to a hundredth of a degree |
| The Bluetooth name that has to be put back | `adapter-name.bin`, only while the console's radio pairs | None |

The sound of a conversation is never written, and no word of it goes to the log or to the reports. What Muse says in a call goes to the chat, encrypted, if it is kept.

## The encryption of `vault.bin`

- **Algorithm:** AES-256-GCM (Mbed TLS). A file that has been changed does not open. Each save has a new random nonce.
- **Key:** `SHA-256("MuseNX2 vault v1|" + serial number + "|" + salt)`. The serial number is the console's, which the system
  gives (`setsys`); the salt is 32 random bytes of `csrng`, made for this file and kept in it.
- **Where the key is:** nowhere. It is worked out each time. There is no key in the source code, nor in the NRO.

## What this protects from, and what it does not

- **Somebody copies the SD card, or finds it:** `vault.bin` does not open on another console, nor with the source code
  alone. They would need the serial number, which is printed on the console and stands in its settings. Whoever has both
  the card and the number **can** work out the key, because the salt is in the file.
- **Another homebrew on your console:** nothing. It can read the card and ask for the same serial number. Run only what
  you trust.
- **If the console's serial number cannot be read** the file is still encrypted, but it is not tied to the console. The
  diagnosis says so ("Key tied to the console").

**The limit today.** libounce (20261127) has no store for an application's secrets, and save data needs a title that a NRO
does not have. It does declare `spl:mig` (`splCrypto…`), which on the first Switch can work out keys of the chip itself:
with one, the card and the serial number would not be enough. Whether an application may open it on Switch 2, and whether
its key stays the same after an update, is not known. The diagnosis asks only if it opens ("Keys of the chip"), and
MuseNX2 will not rest a vault on it until a console has answered. Until then this protects from a lost card, and not from
whoever controls the console.

## To delete and to revoke

1. **Forget the pairing:** Muse › *Forget pairing*, twice. It deletes the access and refresh tokens from the card.
2. **Revoke the device:** in the Muse app, Settings › Devices, remove MuseNX2. Its tokens stop working at Muse's servers,
   wherever a copy may be. When MuseNX2 is connected it deletes its own.
3. **Revoke the SDK token:** at gadgets.muse.ai › Account › SDK tokens. A new one can replace it at any time.
4. **Everything at once:** delete `/switch/MuseNX2/vault.bin`. A card's deleted files may be recovered with tools: if the
   card is lost or sold, do steps 2 and 3 too.

If a card is lost: steps 2 and 3, from the phone or a computer. That is what really closes the door.

## On the way

- TLS 1.2, with Mozilla's roots, the name checked and nothing sent before. The credentials only go to the two servers that
  Meta's SDK allows. Inside there is a second encryption, Noise XX, up to your own VM.
- Pairing: P-256, HKDF and AES-256-GCM of Meta's `mg_link_setup`, whole in the console. A bridge sees only encrypted
  bytes, but the SDK says that pairing of community devices cannot stop an active man in the middle: use your own bridge,
  in your own network. The port is open only while the Muse screen pairs, only a bridge with your code gets in once you have typed one, and nothing is accepted without pressing A.
- The microphone is open only in a conversation that you start and in the two tests of it. **One exception, off by default:** Settings › *Companion: call with the voice*. With it, while Companion is on the screen, the microphone is open to know that somebody speaks. Only its loudness is measured, here, and the sound is thrown away; what called is not sent. The red light is on all that time. A red sign shows it in every
  screen. Muting closes the device itself.
- **The weather of your town** is off until you write one. Then the name goes once to `geocoding-api.open-meteo.com`, and every half an hour its position, rounded to a tenth of a degree (some ten kilometres), to `api.open-meteo.com`, over the same checked TLS. As with any server, it sees your network's address. No key, no account, and nothing of Muse or of the console. The town is neither in the log nor in the reports. Turning it off deletes it.
- **Interrupting by speaking** listens while Muse speaks: the sound is looked at here, and only when somebody does speak over Muse do the last six tenths of a second go to Muse, as the beginning of what you say.
