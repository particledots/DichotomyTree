// Dichotomy Tree Mapper, for Logic's Scripter (MIDI FX). Version 0.1.0.
//
// With "Send as" set to CC or Both, Dichotomy Tree sends each of its four outputs as a MIDI CC on MIDI channel 11
// (unless you changed it): 127 while the output is on, then 0.
//   Gate 1 A   CC 75        Gate 2 A   CC 77
//   Gate 1 B   CC 76        Gate 2 B   CC 78
// This script turns them into jumps of knobs on any plugin BELOW it on the same channel strip (the instrument, or an
// audio effect).
//
// Setup, once per Mac (and again after each new version of this script):
//   Add Scripter in a MIDI FX slot below Dichotomy Tree, click "Open Script in Editor", delete everything, paste this
//   whole file, click "Run Script", close the editor, and in Scripter's preset menu choose "Save As..." and call it
//   "Dichotomy Mapper". From then on it is in Scripter's preset menu.
// Per track:
//   Dichotomy Tree in a MIDI FX slot (Send as: CC or Both), Scripter with the "Dichotomy Mapper" preset below it.
//   For each lane you want: pick a Source, open its Target menu, choose "Learn plug-in parameter" and move the knob
//   you want to switch. The knob sits at Min while the output is off and jumps to Max while it is on (Max below Min
//   turns it upside down). Need more than 8 lanes? Add a second Scripter with the same preset below the first.
//
// Dichotomy Tree's CC messages stop here, so they never reach the instrument. Everything else passes through
// unchanged: your notes and the other plugins' CC.

var PluginParameters = [
    { name: "Dichotomy Tree MIDI channel", type: "lin", minValue: 1, maxValue: 16, numberOfSteps: 15, defaultValue: 11 }
];

var LANES = 8;
// This order is fixed: saved lanes keep their source.
var SOURCES = ["Off", "Gate 1 A", "Gate 1 B", "Gate 2 A", "Gate 2 B"];

for (var lane = 1; lane <= LANES; lane++) {
    PluginParameters.push({ name: "Lane " + lane + " source", type: "menu", valueStrings: SOURCES, defaultValue: 0 });
    PluginParameters.push({ name: "Lane " + lane + " target", type: "target" });
    PluginParameters.push({ name: "Lane " + lane + " min %", type: "lin", minValue: 0, maxValue: 100, numberOfSteps: 1000, defaultValue: 0 });
    PluginParameters.push({ name: "Lane " + lane + " max %", type: "lin", minValue: 0, maxValue: 100, numberOfSteps: 1000, defaultValue: 100 });
}

// CC number -> source
var SOURCE_OF = [];
SOURCE_OF[75] = 1; SOURCE_OF[76] = 2; SOURCE_OF[77] = 3; SOURCE_OF[78] = 4;

var channel = 11;
var laneSource = [], laneMin = [], laneMax = [], laneTarget = [], laneLast = [];
var ready = false;

for (var i = 0; i < LANES; i++) {
    laneSource.push(0); laneMin.push(0); laneMax.push(1); laneLast.push(-1);
    laneTarget.push("Lane " + (i + 1) + " target");
}

function readAll() {
    channel = Math.round(GetParameter("Dichotomy Tree MIDI channel"));
    for (var i = 0; i < LANES; i++) {
        laneSource[i] = Math.round(GetParameter("Lane " + (i + 1) + " source"));
        laneMin[i] = GetParameter("Lane " + (i + 1) + " min %") / 100;
        laneMax[i] = GetParameter("Lane " + (i + 1) + " max %") / 100;
        laneLast[i] = -1;
    }
    ready = true;
}

function ParameterChanged(index, value) {
    if (index == 0) { channel = Math.round(value); return; }
    var lane = Math.floor((index - 1) / 4), which = (index - 1) % 4;
    if (lane < 0 || lane >= LANES) return;
    if (which == 0) laneSource[lane] = Math.round(value);
    else if (which == 2) laneMin[lane] = value / 100;
    else if (which == 3) laneMax[lane] = value / 100;
    laneLast[lane] = -1;
}

function moveLanes(source, on) {
    for (var lane = 0; lane < LANES; lane++) {
        if (laneSource[lane] != source) continue;
        var x = on ? laneMax[lane] : laneMin[lane];
        if (x == laneLast[lane]) continue;
        laneLast[lane] = x;
        var t = new TargetEvent();
        t.target = laneTarget[lane];
        t.value = x;
        t.send();
    }
}

function HandleMIDI(event) {
    if (!ready) readAll();
    if (event instanceof ControlChange && event.channel == channel) {
        var source = SOURCE_OF[event.number];
        if (source !== undefined) {
            moveLanes(source, event.value >= 64);
            return;
        }
    }
    event.send();
}
