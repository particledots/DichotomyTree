// Runs the real Dichotomy Mapper script with a stand-in for Logic's Scripter, fed by the engine's real MIDI stream
// (from dichotomy_ccdump). Adapted from Func Tione's mapper test.
// Usage: DICHOTOMY_CCDUMP=<path to dichotomy_ccdump> node mapper_test.js <Dichotomy-Mapper.js>

"use strict";
const fs = require("fs");
const vm = require("vm");
const { execFileSync } = require("child_process");

let checks = 0, failures = 0;
function expect(ok, what) { checks++; if (!ok) { failures++; console.log("FAIL: " + what); } }

const scriptText = fs.readFileSync(process.argv[2], "utf8");
const dumpExe = process.env.DICHOTOMY_CCDUMP;

function readDump(triggers, channel, sendAs) {
    const lines = execFileSync(dumpExe, [String(triggers), String(channel), String(sendAs)], { maxBuffer: 1 << 28 }).toString().trim().split("\n");
    const d = { events: [], notes: [], onAtEnd: -1 };
    for (const line of lines) {
        const p = line.split(" ");
        if (p[0] === "on-at-end") d.onAtEnd = +p[1];
        else if (p[0] === "note") d.notes.push({ sample: +p[1], channel: +p[2], pitch: +p[3], velocity: +p[4] });
        else d.events.push({ sample: +p[0], channel: +p[1], cc: +p[2], value: +p[3] });
    }
    return d;
}

const CH = 11, OUR_CC = [75, 76, 77, 78];
const dump = readDump(2000, CH, 1);
const events = dump.events;
expect(events.length > 1000, "the engine produced a CC stream (" + events.length + " messages)");
expect(events.every(e => e.channel === CH && OUR_CC.includes(e.cc) && (e.value === 0 || e.value === 127)), "only CC 75-78, 127 or 0, on channel 11");
expect(dump.notes.length === 0, "Send as CC: no notes");
expect(dump.onAtEnd === 0, "nothing left sounding");
const of = n => events.filter(e => e.cc === n);
for (const n of OUR_CC) {
    const p = of(n);
    expect(p.length >= 100 && p.every((e, i) => e.value === (i % 2 === 0 ? 127 : 0)) && p.length % 2 === 0,
           "CC " + n + " alternates 127 / 0 and ends at 0 (" + p.length + " messages)");
}

function makeScripter(text, settings, callParameterChanged) {
    const out = { passed: [], targets: [] };
    class Event { send() { out.passed.push(this); } trace() {} }
    class ControlChange extends Event { constructor(o) { super(); Object.assign(this, { channel: 1, number: 0, value: 0 }, o); } }
    class NoteOn extends Event { constructor(o) { super(); Object.assign(this, { channel: 1, pitch: 60, velocity: 100 }, o); } }
    class NoteOff extends Event { constructor(o) { super(); Object.assign(this, { channel: 1, pitch: 60, velocity: 0 }, o); } }
    class PitchBend extends Event { constructor(o) { super(); Object.assign(this, { channel: 1, value: 0 }, o); } }
    class TargetEvent { constructor() { this.target = ""; this.value = 0; } send() { out.targets.push({ target: this.target, value: this.value }); } }
    const values = {};
    const sandbox = {
        Event, ControlChange, NoteOn, NoteOff, PitchBend, TargetEvent, Math,
        GetParameter: (name) => { if (!(name in values)) throw new Error("GetParameter unknown name " + name); return values[name]; },
        Trace: () => {},
    };
    vm.createContext(sandbox);
    vm.runInContext(text, sandbox);
    const params = vm.runInContext("PluginParameters", sandbox);
    params.forEach(p => { if (p.type !== "target") values[p.name] = p.defaultValue !== undefined ? p.defaultValue : 0; });
    for (const [name, v] of Object.entries(settings)) {
        if (!(name in values)) throw new Error("test uses unknown setting " + name);
        values[name] = v;
        if (callParameterChanged) sandbox.ParameterChanged(params.findIndex(p => p.name === name), v);
    }
    return { sandbox, params, out };
}
const lane = (s, n) => s.out.targets.filter(t => t.target === "Lane " + n + " target").map(t => t.value);
const eq = (a, b) => a.length === b.length && a.every((v, i) => Math.abs(v - b[i]) < 1e-9);

// The script itself
{
    const { params } = makeScripter(scriptText, {}, false);
    expect(params.length === 33, "33 settings (channel + 8 lanes x 4)");
    expect(new Set(params.map(p => p.name)).size === params.length, "setting names are unique");
    expect(params.every(p => ["lin", "menu", "target"].includes(p.type)), "only setting types Scripter knows");
    expect(params[0].defaultValue === 11, "channel 11 by default");
    expect(params.find(p => p.name === "Lane 1 source").valueStrings.join() === "Off,Gate 1 A,Gate 1 B,Gate 2 A,Gate 2 B", "Source menu");
    expect(/^[\x09\x0a\x0d -~]*$/.test(scriptText), "plain characters only (safe to paste)");
}

// Nothing set up: our CC stops, everything else passes
{
    const s = makeScripter(scriptText, {}, false);
    const { ControlChange, NoteOn, NoteOff, PitchBend } = s.sandbox;
    for (const e of events) s.sandbox.HandleMIDI(new ControlChange({ channel: CH, number: e.cc, value: e.value }));
    expect(s.out.passed.length === 0 && s.out.targets.length === 0, "the whole stream stops at the mapper, no knob moves");
    s.sandbox.HandleMIDI(new NoteOn({ pitch: 36 }));
    s.sandbox.HandleMIDI(new NoteOff({ pitch: 36 }));
    s.sandbox.HandleMIDI(new PitchBend({ value: 1000 }));
    s.sandbox.HandleMIDI(new ControlChange({ channel: 1, number: 75, value: 90 }));   // CC 75 on another channel
    s.sandbox.HandleMIDI(new ControlChange({ channel: 14, number: 82, value: 127 })); // Func Tione
    s.sandbox.HandleMIDI(new ControlChange({ channel: 13, number: 75, value: 127 })); // particlehold's channel
    s.sandbox.HandleMIDI(new ControlChange({ channel: CH, number: 74, value: 100 })); // a neighbouring CC
    expect(s.out.passed.length === 7, "everything else passes (" + s.out.passed.length + ")");
}

// Lanes, fed the real stream
for (const viaParameterChanged of [true, false]) {
    const how = viaParameterChanged ? " (changed in the panel)" : " (restored with a project)";
    const s = makeScripter(scriptText, {
        "Lane 1 source": 1, "Lane 2 source": 2, "Lane 2 min %": 30, "Lane 2 max %": 70,
        "Lane 3 source": 3, "Lane 3 min %": 100, "Lane 3 max %": 0, "Lane 4 source": 4 }, viaParameterChanged);
    for (const e of events) s.sandbox.HandleMIDI(new s.sandbox.ControlChange({ channel: CH, number: e.cc, value: e.value }));
    const want = (n, min, max) => of(n).map(e => e.value === 127 ? max : min);
    expect(eq(lane(s, 1), want(75, 0, 1)), "Gate 1 A lane" + how);
    expect(eq(lane(s, 2), want(76, 0.3, 0.7)), "Gate 1 B lane at 30..70%" + how);
    expect(eq(lane(s, 3), want(77, 1, 0)), "Gate 2 A lane upside down" + how);
    expect(eq(lane(s, 4), want(78, 0, 1)), "Gate 2 B lane" + how);
    expect(lane(s, 5).length === 0 && s.out.passed.length === 0, "an Off lane never moves; our CC stops" + how);
}

// Send as Both, and another channel
{
    const b = readDump(500, CH, 2);
    expect(b.events.length > 200 && b.notes.length > 200 && b.onAtEnd === 0, "Both: CC and notes");
    expect(b.notes.every(n => n.channel === CH), "Both: notes on channel 11");
    const d = readDump(500, 7, 1);
    const s = makeScripter(scriptText, { "Dichotomy Tree MIDI channel": 7, "Lane 1 source": 1 }, true);
    for (const e of events.slice(0, 100)) s.sandbox.HandleMIDI(new s.sandbox.ControlChange({ channel: CH, number: e.cc, value: e.value }));
    expect(s.out.targets.length === 0 && s.out.passed.length === 100, "channel 7 set: channel 11 CC is left alone");
    for (const e of d.events) s.sandbox.HandleMIDI(new s.sandbox.ControlChange({ channel: e.channel, number: e.cc, value: e.value }));
    expect(s.out.targets.length > 20 && s.out.passed.length === 100, "channel 7 set: channel 7 CC is mapped and stopped");
}

console.log("mapper tests: " + checks + " checks, " + failures + " failed");
process.exit(failures === 0 ? 0 : 1);
