#pragma once

#include <Arduino.h>

namespace scope {
namespace web_page {

const char INDEX_HTML[] PROGMEM = R"WEBPAGE(
<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>IgoFT Scope</title>
<style>
:root {
    color-scheme: dark;
    --bg: #090d13;
    --panel: #111824;
    --panel2: #0d141e;
    --border: #263548;
    --text: #f3f6fa;
    --muted: #9aa8b8;
    --cyan: #38bdf8;
    --green: #4ade80;
    --yellow: #facc15;
    --purple: #c084fc;
}
* { box-sizing: border-box; }
body {
    margin: 0;
    min-height: 100vh;
    background: var(--bg);
    color: var(--text);
    font-family: Inter, ui-sans-serif, system-ui, -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif;
}
body::before {
    content: "";
    position: fixed;
    inset: 0;
    pointer-events: none;
    opacity: .28;
    background-image:
        linear-gradient(#0c131c 1px, transparent 1px),
        linear-gradient(90deg, #0c131c 1px, transparent 1px);
    background-size: 48px 48px;
}
.app {
    position: relative;
    width: min(1180px, calc(100% - 24px));
    margin: 0 auto;
    padding: 18px 0 30px;
}
.topbar {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 16px;
    margin-bottom: 14px;
}
.brand { display: flex; align-items: baseline; gap: 12px; }
.brand strong { font-size: 24px; letter-spacing: .02em; }
.brand span { color: var(--muted); font-size: 13px; }
.connection {
    display: flex;
    align-items: center;
    gap: 8px;
    color: var(--muted);
    font-size: 13px;
}
.dot {
    width: 9px;
    height: 9px;
    border-radius: 50%;
    background: #64748b;
    box-shadow: 0 0 0 4px rgba(100,116,139,.12);
}
.dot.online {
    background: var(--green);
    box-shadow: 0 0 0 4px rgba(74,222,128,.12);
}
.modebar {
    display: grid;
    grid-template-columns: repeat(4, 1fr);
    gap: 8px;
    margin-bottom: 12px;
}
.mode {
    appearance: none;
    border: 1px solid var(--border);
    background: var(--panel);
    color: var(--muted);
    border-radius: 12px;
    padding: 12px 10px;
    font-weight: 700;
    cursor: pointer;
    transition: .15s ease;
}
.mode:hover { border-color: #3b536f; color: var(--text); }
.mode.active {
    border-color: var(--cyan);
    color: var(--text);
    background: #102131;
}
.panel {
    background: rgba(17,24,36,.96);
    border: 1px solid var(--border);
    border-radius: 16px;
    overflow: hidden;
}
.scope-head {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 12px;
    padding: 12px 14px;
    border-bottom: 1px solid var(--border);
}
.scope-head .name { font-size: 14px; font-weight: 700; }
.scope-head .sub { color: var(--muted); font-size: 12px; margin-top: 2px; }
.run {
    min-width: 100px;
    border: 1px solid #2e6a43;
    background: #10271a;
    color: var(--green);
    border-radius: 10px;
    padding: 9px 14px;
    font-weight: 800;
    cursor: pointer;
}
.run.hold {
    border-color: #806e18;
    background: #28230e;
    color: var(--yellow);
}
.run:disabled { opacity: .35; cursor: default; }
.canvas-wrap {
    position: relative;
    width: 100%;
    aspect-ratio: 16 / 7;
    min-height: 300px;
    background: #05080d;
}
canvas { width: 100%; height: 100%; display: block; }
.placeholder {
    position: absolute;
    inset: 0;
    display: none;
    align-items: center;
    justify-content: center;
    text-align: center;
    padding: 30px;
    background: #080d14;
}
.placeholder.show { display: flex; }
.placeholder strong { display: block; font-size: 26px; margin-bottom: 10px; }
.placeholder span { color: var(--muted); line-height: 1.5; }
.stats {
    display: grid;
    grid-template-columns: repeat(4, 1fr);
    gap: 1px;
    background: var(--border);
    border-top: 1px solid var(--border);
}
.stat { background: var(--panel2); padding: 13px 14px; min-height: 72px; }
.stat .label { color: var(--muted); font-size: 11px; text-transform: uppercase; letter-spacing: .09em; }
.stat .value { margin-top: 5px; font-size: 19px; font-weight: 800; font-variant-numeric: tabular-nums; }
.footer {
    display: flex;
    justify-content: space-between;
    gap: 12px;
    color: var(--muted);
    font-size: 11px;
    padding: 10px 4px 0;
}
.placeholder-icon {
    min-height: 55px;
    margin-bottom: 14px;
    color: var(--green);
    font-size: 42px;
    font-weight: 800;
    font-family: monospace;
}
@media (max-width: 720px) {
    .app { width: min(100% - 14px, 1180px); padding-top: 12px; }
    .brand span { display: none; }
    .modebar { grid-template-columns: repeat(2, 1fr); }
    .canvas-wrap { min-height: 240px; aspect-ratio: 4 / 3; }
    .stats { grid-template-columns: repeat(2, 1fr); }
    .footer { flex-direction: column; }
}
</style>
</head>
<body>
<div class="app">
    <div class="topbar">
        <div class="brand">
            <strong>IgoFT Scope</strong>
            <span>ESP32-S3</span>
        </div>
        <div class="connection">
            <span id="connectionDot" class="dot"></span>
            <span id="connectionText">Connecting...</span>
        </div>
    </div>

    <div class="modebar">
        <button class="mode" data-mode="oscilloscope">Oscilloscope</button>
        <button class="mode" data-mode="component">Component</button>
        <button class="mode" data-mode="signature">Signature</button>
        <button class="mode" data-mode="logic">Logic</button>
    </div>

    <section class="panel">
        <div class="scope-head">
            <div>
                <div id="modeTitle" class="name">Oscilloscope</div>
                <div id="modeSub" class="sub">Live waveform over WebSocket</div>
            </div>
            <button id="runButton" class="run">RUN</button>
        </div>

        <div class="canvas-wrap">
            <canvas id="scope"></canvas>
            <div id="placeholder" class="placeholder">
                <div>
                    <div id="placeholderIcon" class="placeholder-icon"></div>
                    <strong id="placeholderTitle"></strong>
                    <span id="placeholderText"></span>
                </div>
            </div>
        </div>

        <div class="stats">
            <div class="stat"><div id="statLabel1" class="label">Frequency</div><div id="frequency" class="value">--</div></div>
            <div class="stat"><div id="statLabel2" class="label">Period</div><div id="period" class="value">--</div></div>
            <div class="stat"><div id="statLabel3" class="label">Vpp</div><div id="vpp" class="value">--</div></div>
            <div class="stat"><div id="statLabel4" class="label">Sample rate</div><div id="sampleRate" class="value">--</div></div>
        </div>
    </section>

    <div class="footer">
        <span>Local ESP32-S3 Web UI</span>
        <span>Control and display use one shared instrument state</span>
    </div>
</div>

<script>
const canvas = document.getElementById('scope');
const ctx = canvas.getContext('2d');
const placeholder = document.getElementById('placeholder');
const placeholderTitle = document.getElementById('placeholderTitle');
const placeholderText = document.getElementById('placeholderText');
const placeholderIcon = document.getElementById('placeholderIcon');
const modeTitle = document.getElementById('modeTitle');
const modeSub = document.getElementById('modeSub');
const runButton = document.getElementById('runButton');
const connectionDot = document.getElementById('connectionDot');
const connectionText = document.getElementById('connectionText');

const statLabel1 = document.getElementById('statLabel1');
const statLabel2 = document.getElementById('statLabel2');
const statLabel3 = document.getElementById('statLabel3');
const statLabel4 = document.getElementById('statLabel4');

const statValue1 = document.getElementById('frequency');
const statValue2 = document.getElementById('period');
const statValue3 = document.getElementById('vpp');
const statValue4 = document.getElementById('sampleRate');

let socket = null;
let currentMode = 'oscilloscope';
let hold = false;
let lastFrame = null;
let lastLogicCapture = null;
let reconnectTimer = null;

const modeNames = {
    oscilloscope: 'Oscilloscope',
    component: 'Component Analyzer',
    signature: 'Signature Analyzer',
    logic: 'Logic Analyzer'
};

function applyComponent(data) {
    if (currentMode !== 'component') return;

    const type = data.component || 'UNKNOWN';

    placeholderTitle.textContent = type;

    let icon = '?';
    let text = '';

    if (type === 'OPEN') {
        icon = '○     ○';
        text = 'No component connected';
    }
    else if (type === 'SHORT') {
        icon = '●────●';
        text = 'Short circuit';
    }
    else if (type === 'RESISTOR') {
        icon = '─/\\/\\/─';

        const resistance = Number(data.resistance || 0);

        if (resistance >= 1000000) {
            text = (resistance / 1000000).toFixed(2) + ' MΩ';
        }
        else if (resistance >= 1000) {
            text = (resistance / 1000).toFixed(2) + ' kΩ';
        }
        else {
            text = resistance.toFixed(0) + ' Ω';
        }
    }
    else if (type === 'DIODE') {
        icon = '──>|──';
        text =
            data.anode +
            ' → ' +
            data.cathode +
            '   Vf ' +
            (Number(data.vfMv) / 1000).toFixed(3) +
            ' V';
    }
    else if (type === 'N-MOSFET' || type === 'P-MOSFET') {
        icon = type === 'N-MOSFET' ? 'N-MOS' : 'P-MOS';
        text =
            'G:' + data.gate +
            '  D:' + data.drain +
            '  S:' + data.source +
            '   Body diode ' +
            (Number(data.vfMv) / 1000).toFixed(3) +
            ' V';
    }

    placeholderIcon.textContent = icon;
    placeholderText.textContent = text;
}

function resizeCanvas() {
    const ratio = window.devicePixelRatio || 1;
    const rect = canvas.getBoundingClientRect();
    const width = Math.max(1, Math.round(rect.width * ratio));
    const height = Math.max(1, Math.round(rect.height * ratio));

    if (canvas.width !== width || canvas.height !== height) {
        canvas.width = width;
        canvas.height = height;
    }

    drawCurrent();
}

function drawGrid() {
    const w = canvas.width;
    const h = canvas.height;

    ctx.fillStyle = '#05080d';
    ctx.fillRect(0, 0, w, h);

    ctx.strokeStyle = '#182333';
    ctx.lineWidth = Math.max(1, window.devicePixelRatio || 1);
    ctx.beginPath();

    for (let i = 1; i < 10; i++) {
        const x = w * i / 10;

        ctx.moveTo(x, 0);
        ctx.lineTo(x, h);
    }

    for (let i = 1; i < 5; i++) {
        const y = h * i / 5;

        ctx.moveTo(0, y);
        ctx.lineTo(w, y);
    }

    ctx.stroke();
}

function drawScope(frame) {
    drawGrid();

    if (
        !frame ||
        currentMode !== 'oscilloscope' ||
        !Array.isArray(frame.points) ||
        frame.points.length < 2
    ) {
        return;
    }

    const min = frame.viewMin;
    const max = frame.viewMax;
    const range = Math.max(1, max - min);
    const w = canvas.width;
    const h = canvas.height;

    ctx.strokeStyle = '#4ade80';
    ctx.lineWidth = Math.max(1.5, 1.4 * (window.devicePixelRatio || 1));
    ctx.lineJoin = 'round';
    ctx.lineCap = 'round';
    ctx.beginPath();

    frame.points.forEach((raw, i) => {
        const x = i * (w - 1) / (frame.points.length - 1);
        const normalized = Math.min(1, Math.max(0, (raw - min) / range));
        const y = h - normalized * h;

        if (i === 0) {
            ctx.moveTo(x, y);
        }
        else {
            ctx.lineTo(x, y);
        }
    });

    ctx.stroke();
}

function decodeLogicData(hex) {
    if (typeof hex !== 'string' || hex.length < 2) {
        return [];
    }

    const samples = new Uint8Array(Math.floor(hex.length / 2));

    for (let i = 0; i < samples.length; i++) {
        samples[i] = parseInt(hex.slice(i * 2, i * 2 + 2), 16);
    }

    return samples;
}

function drawLogic(capture) {
    const w = canvas.width;
    const h = canvas.height;

    ctx.fillStyle = '#05080d';
    ctx.fillRect(0, 0, w, h);

    if (
        !capture ||
        currentMode !== 'logic' ||
        !capture.samples ||
        capture.samples.length < 2
    ) {
        ctx.fillStyle = '#9aa8b8';
        ctx.font = `${13 * (window.devicePixelRatio || 1)}px sans-serif`;
        ctx.fillText('Press CAPTURE to acquire digital channels', 18, 28);

        return;
    }

    const ratio = window.devicePixelRatio || 1;
    const labelWidth = Math.round(52 * ratio);
    const rightPadding = Math.round(10 * ratio);
    const graphX = labelWidth;
    const graphW = Math.max(1, w - graphX - rightPadding);
    const channelCount = Math.min(8, Math.max(1, capture.channelCount || 8));
    const channelHeight = h / channelCount;

    ctx.strokeStyle = '#182333';
    ctx.lineWidth = Math.max(1, ratio);

    for (let division = 0; division <= 10; division++) {
        const x = graphX + graphW * division / 10;

        ctx.beginPath();
        ctx.moveTo(x, 0);
        ctx.lineTo(x, h);
        ctx.stroke();
    }

    ctx.font = `${11 * ratio}px monospace`;
    ctx.textBaseline = 'middle';

    for (let channel = 0; channel < channelCount; channel++) {
        const top = channel * channelHeight;
        const highY = top + channelHeight * 0.28;
        const lowY = top + channelHeight * 0.72;

        ctx.strokeStyle = '#182333';
        ctx.beginPath();
        ctx.moveTo(0, top + channelHeight);
        ctx.lineTo(w, top + channelHeight);
        ctx.stroke();

        ctx.fillStyle = '#f3f6fa';
        ctx.fillText('CH' + channel, Math.round(8 * ratio), top + channelHeight / 2);

        ctx.strokeStyle = '#4ade80';
        ctx.lineWidth = Math.max(1.4, 1.3 * ratio);
        ctx.beginPath();

        let previousState = (capture.samples[0] & (1 << channel)) !== 0;
        let previousY = previousState ? highY : lowY;

        ctx.moveTo(graphX, previousY);

        for (let i = 1; i < capture.samples.length; i++) {
            const x = graphX + i * graphW / (capture.samples.length - 1);
            const state = (capture.samples[i] & (1 << channel)) !== 0;
            const y = state ? highY : lowY;

            if (state !== previousState) {
                ctx.lineTo(x, previousY);
                ctx.lineTo(x, y);
            }

            ctx.lineTo(x, y);

            previousState = state;
            previousY = y;
        }

        ctx.stroke();
    }

    if (capture.sampleCount > 1) {
        const triggerRatio =
            Math.min(1, Math.max(0, capture.triggerIndex / (capture.sampleCount - 1)));

        const triggerX = graphX + triggerRatio * graphW;

        ctx.strokeStyle = '#38bdf8';
        ctx.lineWidth = Math.max(1, ratio);
        ctx.beginPath();
        ctx.moveTo(triggerX, 0);
        ctx.lineTo(triggerX, h);
        ctx.stroke();
    }
}

function drawCurrent() {
    if (currentMode === 'logic') {
        drawLogic(lastLogicCapture);

        return;
    }

    drawScope(lastFrame);
}

function formatFrequency(value, reliable) {
    if (!value || value <= 0) return '--';
    if (!reliable) return 'LIMIT';
    if (value >= 1000000) return (value / 1000000).toFixed(2) + ' MHz';
    if (value >= 1000) return (value / 1000).toFixed(2) + ' kHz';

    return value.toFixed(1) + ' Hz';
}

function formatPeriod(us) {
    if (!us || us <= 0) return '--';
    if (us >= 1000) return (us / 1000).toFixed(3) + ' ms';

    return us.toFixed(1) + ' us';
}

function formatSampleRate(rate) {
    if (!rate || rate <= 0) return '--';
    if (rate >= 1000000) return (rate / 1000000).toFixed(2) + ' MS/s';
    if (rate >= 1000) return (rate / 1000).toFixed(1) + ' kS/s';

    return rate.toFixed(0) + ' S/s';
}

function formatCaptureWindow(sampleCount, sampleRate) {
    if (!sampleCount || !sampleRate) return '--';

    const seconds = sampleCount / sampleRate;

    if (seconds < 0.001) {
        return (seconds * 1000000).toFixed(1) + ' us';
    }

    if (seconds < 1) {
        return (seconds * 1000).toFixed(3) + ' ms';
    }

    return seconds.toFixed(3) + ' s';
}

function setScopeStatLabels() {
    statLabel1.textContent = 'Frequency';
    statLabel2.textContent = 'Period';
    statLabel3.textContent = 'Vpp';
    statLabel4.textContent = 'Sample rate';
}

function setLogicStatLabels() {
    statLabel1.textContent = 'Sample rate';
    statLabel2.textContent = 'Samples';
    statLabel3.textContent = 'Trigger';
    statLabel4.textContent = 'Capture window';
}

function clearMeasurements() {
    statValue1.textContent = '--';
    statValue2.textContent = '--';
    statValue3.textContent = '--';
    statValue4.textContent = '--';
}

function showLogicMeasurements(capture) {
    if (!capture) {
        clearMeasurements();

        return;
    }

    statValue1.textContent = formatSampleRate(capture.sampleRate);
    statValue2.textContent = capture.sampleCount ? String(capture.sampleCount) : '--';

    const edge = capture.triggerFalling ? 'FALLING' : 'RISING';
    statValue3.textContent = 'CH' + capture.triggerChannel + ' ' + edge;

    statValue4.textContent =
        formatCaptureWindow(capture.sampleCount, capture.sampleRate);
}

function setMode(mode) {
    currentMode = mode || 'oscilloscope';

    document.querySelectorAll('.mode').forEach(button => {
        button.classList.toggle('active', button.dataset.mode === currentMode);
    });

    modeTitle.textContent = modeNames[currentMode] || 'Oscilloscope';

    const isScope = currentMode === 'oscilloscope';
    const isLogic = currentMode === 'logic';
    const usesCanvas = isScope || isLogic;

    placeholder.classList.toggle('show', !usesCanvas);
    runButton.disabled =
        currentMode !== 'oscilloscope' &&
        currentMode !== 'component' &&
        currentMode !== 'logic';

    runButton.classList.remove('hold');

    if (isScope) {
        setScopeStatLabels();
        modeSub.textContent = 'Live waveform over WebSocket';
        runButton.textContent = hold ? 'HOLD' : 'RUN';
        runButton.classList.toggle('hold', hold);

        if (lastFrame) {
            applyFrame(lastFrame);
        }
        else {
            clearMeasurements();
            drawScope(null);
        }

        return;
    }

    if (isLogic) {
        setLogicStatLabels();
        modeSub.textContent = '8 digital channels from RP2040';
        runButton.textContent = 'CAPTURE';
        showLogicMeasurements(lastLogicCapture);
        drawLogic(lastLogicCapture);

        return;
    }

    clearMeasurements();

    if (currentMode === 'component') {
        setScopeStatLabels();
        modeSub.textContent = 'Component identification and measurement';
        runButton.textContent = 'TEST';

        placeholderIcon.textContent = 'A   B   C';
        placeholderTitle.textContent = 'READY TO TEST';
        placeholderText.innerHTML =
            'Connect component to A / B / C<br>' +
            'and press TEST or the encoder.<br><br>' +
            '<b>R &nbsp; DIODE &nbsp; BJT &nbsp; MOSFET</b>';

        return;
    }

    setScopeStatLabels();
    placeholderIcon.textContent = '...';
    placeholderTitle.textContent = 'COMING SOON';
    placeholderText.textContent = 'This feature is under development.';
    modeSub.textContent = 'Feature under development';
}

function setHold(value) {
    hold = !!value;

    if (currentMode !== 'oscilloscope') return;

    runButton.textContent = hold ? 'HOLD' : 'RUN';
    runButton.classList.toggle('hold', hold);
}

function applyState(data) {
    if (data.mode) setMode(data.mode);
    if (typeof data.hold === 'boolean') setHold(data.hold);
}

function applyFrame(data) {
    lastFrame = data;

    if (currentMode !== 'oscilloscope') return;

    setScopeStatLabels();

    statValue1.textContent =
        formatFrequency(data.frequency, data.frequencyReliable);

    statValue2.textContent =
        formatPeriod(data.periodUs);

    statValue3.textContent =
        (data.vpp || 0).toFixed(2) + ' V';

    statValue4.textContent =
        formatSampleRate(data.sampleRate);

    drawScope(data);
}

function applyLogic(data) {
    data.samples = decodeLogicData(data.data);
    delete data.data;

    lastLogicCapture = data;

    if (currentMode !== 'logic') return;

    setLogicStatLabels();
    showLogicMeasurements(data);
    drawLogic(data);
}

function send(message) {
    if (socket && socket.readyState === WebSocket.OPEN) {
        socket.send(message);
    }
}

function connect() {
    clearTimeout(reconnectTimer);

    const protocol = location.protocol === 'https:' ? 'wss:' : 'ws:';
    socket = new WebSocket(protocol + '//' + location.host + '/ws');

    socket.onopen = () => {
        connectionDot.classList.add('online');
        connectionText.textContent = 'Connected';
        send('GET_STATE');
    };

    socket.onmessage = event => {
        try {
            const data = JSON.parse(event.data);

            if (data.type === 'frame') {
                applyFrame(data);
            }
            else if (data.type === 'state') {
                applyState(data);
            }
            else if (data.type === 'component') {
                applyComponent(data);
            }
            else if (data.type === 'logic') {
                applyLogic(data);
            }
        }
        catch (error) {
            console.error(error);
        }
    };

    socket.onclose = () => {
        connectionDot.classList.remove('online');
        connectionText.textContent = 'Reconnecting...';
        reconnectTimer = setTimeout(connect, 1000);
    };

    socket.onerror = () => socket.close();
}

document.querySelectorAll('.mode').forEach(button => {
    button.addEventListener('click', () => {
        send('MODE:' + button.dataset.mode);
    });
});

runButton.addEventListener('click', () => {
    if (currentMode === 'oscilloscope') {
        send('HOLD:' + (hold ? '0' : '1'));
    }
    else if (currentMode === 'component' || currentMode === 'logic') {
        send('ACTION');
    }
});

window.addEventListener('resize', resizeCanvas);

resizeCanvas();
setMode('oscilloscope');
connect();
</script>
</body>
</html>
)WEBPAGE";

} // namespace web_page
} // namespace scope
