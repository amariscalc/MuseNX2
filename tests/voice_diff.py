#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""MuseNX2's voice protocol against Meta's VoiceCall (linux/src/musegadget/voice_call.py), event by event:
python3 tests/voice_diff.py build/host/link-probe [calls]
Both get the same random calls: turns, interruptions, replies out of order, wrong events. What each one plays, shows and
flushes, and where it gives up, must be the same. The calls are invented here; the judge is Meta's code (MUSE_SDK)."""
import asyncio, base64, json, os, pathlib, random, struct, subprocess, sys
ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(pathlib.Path(os.environ.get("MUSE_SDK", ROOT / ".deps/muse-gadget-sdk")) / "linux/src"))
import logging; logging.disable(logging.CRITICAL)
from musegadget import voice_call as vc
MEDIA = "continuous_audio_video.delta"
def pcm(r):
    n = r.choice([0, 3, 960, 1300]); v = r.choice([0, 0, 1, 700, 5000]); return struct.pack("<h", v) * n
def sound(r, data):
    if r.random() < .8:
        a = {"audio_frames": base64.b64encode(data).decode()}
        if r.random() < .5: a["format"] = {"type": r.choice(["audio/pcm", ""]), "rate": 24000}
        if r.random() < .5: a["num_channels"] = 1
        e = {"type": MEDIA, "audio_delta": a}
        if r.random() < .9: e["response_id"] = "p%d" % r.randrange(8)
        return e
    return {"type": r.choice(["response.output_audio.delta", "response.audio.delta"]), "delta": base64.b64encode(data).decode()}
def wrong(r):
    return r.choice([
        {"type": "error"}, {"type": "error", "error": {"code": "session_dead"}}, {"type": 3}, {"type": "hatch.voice.switch_input_hold", "held": 1},
        {"type": "hatch.voice.turn_started", "item_id": "i1"}, {"type": MEDIA, "audio_delta": {"audio_frames": "AAA"}}, {"type": MEDIA, "audio_delta": 5},
        {"type": MEDIA, "audio_delta": {"audio_frames": "AAAA", "format": {"type": "audio/pcm", "rate": 16000}}},
        {"type": MEDIA, "audio_delta": {"audio_frames": "AAA=", "num_channels": 2}}, {"type": "hatch.voice.session", "call_id": "other", "session_id": "s"},
        {"type": "hatch.voice.turn_started", "item_id": "other", "submission_message_id": "m0"}])
def event(r, strange):
    i, m, a = "i%d" % r.randrange(5), "m%d" % r.randrange(7), "r%d" % r.randrange(6)
    if r.random() < strange: return wrong(r)
    k = r.random()
    if k < .34: return sound(r, pcm(r))
    if k < .42: return {"type": "input_audio_buffer.speech_started", **({"item_id": i} if r.random() < .9 else {})}
    if k < .53: return {"type": "hatch.voice.turn_started", "submission_message_id": m, "item_id": "i" + m[1:] if r.random() < .8 else "i%d" % (int(m[1:]) % 5)} if strange else \
                       {"type": "hatch.voice.turn_started", "submission_message_id": m, "item_id": "i%d" % (int(m[1:]) % 5)}
    if k < .61: return {"type": "hatch.voice.turn_settled", **({"response_message_id": m} if r.random() < .8 else {}), "async_handoffs_pending": r.choice([0, 0, 1, 2, True, None, "0", -1])}
    if k < .65: return {"type": "hatch.voice.input_suppressed", "item_id": i}
    if k < .75: return {"type": "response.created", "response": {"id": a, **({"submission_message_id": m} if r.random() < .5 else {})}}
    if k < .83: return {"type": r.choice(["response.done", "response.completed"]), "response": {"id": a, "status": r.choice(["completed", "cancelled", "failed"])}}
    if k < .94: return {"type": "response.output_audio_transcript.delta", "delta": r.choice(["hola ", "¿qué tal? ", "", "ñ"])}
    if k < .96: return {"type": "response.output_audio_transcript.done", "transcript": "todo"}
    if k < .98: return {"type": "hatch.voice.switch_input_hold", "held": r.random() < .5}
    if k < .985: return {"type": "error", "error": {"code": "backend_error", "message": "SECRETO"}}
    if k < .99: return {"type": "conversation.item.added", "item": {"type": "session_control", "call_id": "c", "name": r.choice([" Stop ", "stop", "wait"])}}
    return {"type": "something.new", "x": [1, {"y": None}]}
class Output:
    def write(self, pcm): pass
    def flush(self): return 0
async def meta(call_id, events):
    """What Meta's client does with them, one list of events for each line."""
    log, now = [], []
    names = {vc.ResponseStarted: "started", vc.ResponseDone: "done", vc.TranscriptDelta: "words", vc.TranscriptDone: "all"}
    def seen(e):
        t = type(e)
        if t in names: now.append([names[t], getattr(e, "response_id", None) or "", getattr(e, "text", None) or getattr(e, "status", None) or ""])
        elif t is vc.AudioChunk: now.append(["audio", e.response_id or "", len(e.pcm) // 2])
        elif t is vc.Working: now.append(["working", e.active if hasattr(e, "active") else list(vars(e).values())[0]])
        elif t is vc.InputSuppressed: now.append(["suppressed"])
    call = vc.VoiceCall(None, device_id="d", on_event=seen); call.call_id = call_id; call._output = Output()
    real_flush, real_hold = call._flush, call.held
    def flush(): now.append(["flush"]); real_flush()
    call._flush = flush
    async def nothing(*a, **k): return None
    call._start = nothing; call._drain_playback = nothing
    sent = []
    async def send(e): sent.append(e)
    call._event = send
    async def lines(stream):
        for e in events:
            if e == "!":
                sent.clear(); await call.barge_in()
                if sent: now.append(["cancel", sent[0]["response_id"]])
            else: yield e
            held = call.held; call._playback.clear(); call._playback_bytes = 0
            log.append(list(now) + [["state", call.ready.is_set(), held, call._working, len(call._active_turns)]]); now.clear()
    vc.read_ndjson = lines
    try: await call._receive()
    except (ValueError, ConnectionError): log.append(["error"]); return log
    if call.reason == "remote_stop": log.append(list(now) + ["stop"])
    return log
def join(events):  # audio held in one piece or in several is the same audio
    out = []
    for e in events:
        if out and e[0] == "audio" and out[-1][0] == "audio" and out[-1][1] == e[1]: out[-1] = ["audio", e[1], out[-1][2] + e[2]]
        else: out.append(e)
    return out
def main():
    calls, r, bad, events_seen, kinds = int(sys.argv[2]) if len(sys.argv) > 2 else 3000, random.Random(7), 0, 0, {}
    probe = subprocess.Popen([sys.argv[1], "voice"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    for n in range(calls):
        cid, strange = "call-%d" % n, r.choice([0, 0, 0, .02])
        start = {"type": "hatch.voice.session", "call_id": cid, "session_id": "s", **({"thread_id": "t"} if r.random() < .5 else {})}
        events = [event(r, strange) for _ in range(r.randrange(3))] + [start] + ["!" if r.random() < .03 else event(r, strange) for _ in range(r.randrange(10, 120))]
        theirs = asyncio.run(meta(cid, events))
        probe.stdin.write("new %s\n" % cid + "".join((e if e == "!" else json.dumps(e, ensure_ascii=r.random() < .5)) + "\n" for e in events) + "end\n"); probe.stdin.flush()
        ours = []
        while (line := probe.stdout.readline().strip()) != "end":
            if not line: sys.exit("the probe died in call %d" % n)
            ours.append(json.loads(line))
        for i, one in enumerate(theirs):
            events_seen += 1; mine = ours[i] if i < len(ours) else None
            if one != ["error"]: one, mine = join(one), join(mine) if mine else mine
            for e in one: kinds[e if isinstance(e, str) else e[0]] = kinds.get(e if isinstance(e, str) else e[0], 0) + 1
            if one != mine:
                bad += 1
                if bad < 4: print("call", n, "line", i, json.dumps(events[i])[:200], "\n  Meta", one, "\n  ours", mine)
                break
    print("%d calls, %d lines, %d different; what was compared: %s" % (calls, events_seen, bad, dict(sorted(kinds.items()))))
    sys.exit(bad > 0)
main()
