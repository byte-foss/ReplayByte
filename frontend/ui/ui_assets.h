#pragma once

#include <windows.h>

#include <string>

#include "frontend/ui/ui_icons_data.h"

namespace ce::ui {
namespace detail {

inline void ReplaceToken(std::string& doc, const char* token, const char* replacement) {
    const std::string needle(token);
    size_t pos = 0;
    while ((pos = doc.find(needle, pos)) != std::string::npos) {
        doc.replace(pos, needle.size(), replacement);
        pos += std::char_traits<char>::length(replacement);
    }
}

inline std::wstring Utf8ToWideHtml(std::string doc) {
    ReplaceToken(doc, "{{LOGO}}", kAsset_REPLAYBYTE_LOGO);
    ReplaceToken(doc, "{{REC}}", kAsset_ICON_RECORD);
    ReplaceToken(doc, "{{REPLAY}}", kAsset_ICON_REPLAY);
    ReplaceToken(doc, "{{SHOT}}", kAsset_ICON_SCREENSHOT);
    ReplaceToken(doc, "{{CAM}}", kAsset_ICON_CAMCORDER);
    ReplaceToken(doc, "{{QUAL}}", kAsset_ICON_QUALITY);
    ReplaceToken(doc, "{{FPS}}", kAsset_ICON_FPS);
    ReplaceToken(doc, "{{MON}}", kAsset_ICON_MONITOR);
    ReplaceToken(doc, "{{WAVE}}", kAsset_ICON_AUDIOWAVE);
    ReplaceToken(doc, "{{AUDIO}}", kAsset_ICON_AUDIO);
    ReplaceToken(doc, "{{MIC}}", kAsset_ICON_MIC);
    ReplaceToken(doc, "{{BITRATE}}", kAsset_ICON_BITRATE);
    ReplaceToken(doc, "{{FOLDER}}", kAsset_ICON_FOLDER);
    ReplaceToken(doc, "{{SETTINGS}}", kAsset_ICON_SETTINGS);
    ReplaceToken(doc, "{{PAUSE}}", kAsset_ICON_PAUSE);
    ReplaceToken(doc, "{{PLAY}}", kAsset_ICON_PLAY);

    const int n = MultiByteToWideChar(CP_UTF8, 0, doc.data(), static_cast<int>(doc.size()), nullptr, 0);
    if (n <= 0)
        return {};
    std::wstring wide(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, doc.data(), static_cast<int>(doc.size()), wide.data(), n);
    return wide;
}

}

inline std::wstring GetSideOverlayHtml() {
    std::string html = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width,initial-scale=1" />
<title>ReplayByte</title>
<style>
  :root {
    color-scheme: dark;
    --bg: #08090d;
    --surface: rgba(20, 23, 32, 0.88);
    --surface-solid: #141720;
    --surface-hi: rgba(30, 34, 46, 0.96);
    --line: rgba(255, 255, 255, 0.065);
    --line-hi: rgba(255, 255, 255, 0.13);
    --accent: #ff2638;
    --accent-hi: #ff4757;
    --accent-soft: rgba(255, 38, 56, 0.14);
    --accent-line: rgba(255, 38, 56, 0.52);
    --text: #f3f5fa;
    --text-2: #b9c0d0;
    --muted: #7b8296;
    --amber: #f59e0b;
    --green: #22c55e;
    --r-lg: 13px;
    --r-md: 10px;
    --r-sm: 7px;
    --ease: cubic-bezier(0.22, 1, 0.36, 1);
    --spring: cubic-bezier(0.34, 1.45, 0.64, 1);
  }

  * { box-sizing: border-box; -webkit-user-select: none; user-select: none; }
  html, body {
    margin: 0; padding: 0; width: 100%; height: 100%;
    background: transparent !important; overflow: hidden;
    font-family: "Segoe UI Variable Text", "Segoe UI", system-ui, sans-serif;
    color: var(--text); -webkit-font-smoothing: antialiased;
  }
  button { font: inherit; color: inherit; margin: 0; }
  :focus-visible { outline: 2px solid var(--accent); outline-offset: 2px; }
  :focus:not(:focus-visible) { outline: none; }

  .drawer {
    position: relative; width: 100%; height: 100%;
    display: flex; flex-direction: column; gap: 12px;
    padding: 16px 14px 14px;
    background:
      radial-gradient(320px 210px at 14% -4%, rgba(255, 38, 56, 0.11), transparent 72%),
      radial-gradient(240px 200px at 96% 100%, rgba(255, 255, 255, 0.03), transparent 70%),
      linear-gradient(180deg, #0f1219 0%, #090a0f 55%, #07080b 100%);
    box-shadow:
      inset 0 1px 0 rgba(255, 255, 255, 0.08),
      inset -1px 0 0 rgba(255, 255, 255, 0.04);
    border-right: 1px solid rgba(255, 255, 255, 0.1);
    transform: translate3d(0, 0, 0);
    opacity: 1;
    will-change: transform, opacity;
    transition: transform 240ms var(--ease), opacity 190ms ease;
  }
  .drawer.anim-closed {
    transform: translate3d(-32px, 0, 0) scale(0.985);
    opacity: 0;
    pointer-events: none;
  }

  /* Header */
  .head {
    position: relative;
    display: flex; align-items: center; justify-content: space-between;
    padding-bottom: 12px; flex-shrink: 0;
  }
  .head::after {
    content: ""; position: absolute; left: 0; right: 0; bottom: 0; height: 1px;
    background: linear-gradient(90deg, rgba(255, 38, 56, 0.42), rgba(255, 255, 255, 0.09) 48%, rgba(255, 255, 255, 0.02));
  }
  .brand { display: flex; align-items: center; gap: 10px; }
  .brand img {
    width: 28px; height: 28px; object-fit: contain;
    filter: drop-shadow(0 2px 6px rgba(0, 0, 0, 0.55));
    transition: transform 220ms var(--spring);
  }
  .brand:hover img { transform: scale(1.06); }
  .brand-title { font-size: 16px; font-weight: 700; letter-spacing: -0.15px; }
  .brand-title span { color: var(--accent-hi); }
  .head-right { display: flex; align-items: center; gap: 7px; }
  .hk-pill {
    padding: 4px 8px; border-radius: var(--r-sm);
    font-size: 10px; font-weight: 700; letter-spacing: 0.6px; color: var(--text-2);
    background: linear-gradient(180deg, #181c27 0%, #10131b 100%);
    border: 1px solid rgba(255, 255, 255, 0.11);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.07), 0 2px 0 #050609;
    font-variant-numeric: tabular-nums;
  }
  .icon-btn {
    width: 30px; height: 30px; border-radius: var(--r-sm);
    display: inline-flex; align-items: center; justify-content: center; cursor: pointer;
    background: linear-gradient(180deg, rgba(28, 32, 44, 0.9), rgba(18, 20, 28, 0.95));
    border: 1px solid var(--line-hi);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.07), 0 2px 8px rgba(0, 0, 0, 0.35);
    transition: background 180ms var(--ease), border-color 180ms var(--ease), transform 140ms var(--spring), box-shadow 180ms var(--ease);
  }
  .icon-btn:hover {
    background: linear-gradient(180deg, rgba(38, 43, 58, 0.95), rgba(24, 27, 38, 0.98));
    border-color: rgba(255, 255, 255, 0.22);
    transform: translateY(-1px);
  }
  .icon-btn:active { transform: scale(0.92); }
  .icon-btn.on {
    border-color: var(--accent-line);
    background: linear-gradient(180deg, rgba(255, 38, 56, 0.22), rgba(143, 34, 45, 0.14));
    box-shadow: inset 0 1px 0 rgba(255, 160, 170, 0.2), 0 0 14px rgba(255, 38, 56, 0.22);
  }
  .icon-btn img { width: 15px; height: 15px; object-fit: contain; transition: transform 240ms var(--ease); }
  .icon-btn:hover img { transform: rotate(22deg); }

  /* Two views: capture and settings */
  .view-wrap { position: relative; flex: 1; min-height: 0; overflow: hidden; }
  .view {
    position: absolute; inset: 0;
    display: flex; flex-direction: column; gap: 13px;
    overflow-y: auto; padding: 3px 4px 4px 2px;
    transition: transform 250ms var(--ease), opacity 200ms ease;
  }
  .view::-webkit-scrollbar { width: 4px; }
  .view::-webkit-scrollbar-thumb { background: rgba(255, 255, 255, 0.12); border-radius: 4px; }
  .view::-webkit-scrollbar-thumb:hover { background: rgba(255, 255, 255, 0.22); }
  .view.hidden-left { transform: translateX(-18px) scale(0.985); opacity: 0; pointer-events: none; }
  .view.hidden-right { transform: translateX(18px) scale(0.985); opacity: 0; pointer-events: none; }

  /* Action tiles */
  .tiles { display: grid; grid-template-columns: repeat(4, 1fr); gap: 7px; flex-shrink: 0; }
  .tile {
    position: relative; overflow: hidden;
    display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 6px;
    min-height: 76px; padding: 10px 4px 9px;
    background: linear-gradient(165deg, rgba(27, 31, 43, 0.92) 0%, rgba(16, 18, 26, 0.96) 100%);
    border: 1px solid rgba(255, 255, 255, 0.09);
    border-radius: var(--r-lg);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.07), 0 4px 12px rgba(0, 0, 0, 0.32);
    color: var(--text-2); cursor: pointer;
    transition:
      background 190ms var(--ease),
      border-color 190ms var(--ease),
      color 190ms var(--ease),
      box-shadow 200ms var(--ease),
      transform 160ms var(--spring);
  }
  .tile::before {
    content: ""; position: absolute; inset: 0; pointer-events: none;
    background: linear-gradient(125deg, rgba(255, 255, 255, 0.14) 0%, rgba(255, 255, 255, 0) 48%);
    opacity: 0; transform: translateX(-35%);
    transition: opacity 220ms ease, transform 340ms var(--ease);
  }
  .tile img {
    width: 20px; height: 20px; object-fit: contain;
    filter: drop-shadow(0 2px 4px rgba(0, 0, 0, 0.45));
    transition: transform 200ms var(--spring);
  }
  .tile-lbl { font-size: 11px; font-weight: 600; line-height: 1.2; text-align: center; font-variant-numeric: tabular-nums; }
  .tile:hover {
    background: linear-gradient(165deg, rgba(36, 41, 56, 0.96) 0%, rgba(21, 24, 34, 0.98) 100%);
    border-color: rgba(255, 255, 255, 0.2);
    color: var(--text);
    transform: translateY(-2px);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.12), 0 8px 18px rgba(0, 0, 0, 0.45);
  }
  .tile:hover::before { opacity: 1; transform: translateX(18%); }
  .tile:hover img { transform: scale(1.08); }
  .tile:active { transform: translateY(0) scale(0.95); }
  .tile.active {
    background: linear-gradient(165deg, rgba(64, 22, 30, 0.92) 0%, rgba(30, 14, 19, 0.96) 100%);
    border-color: rgba(255, 56, 74, 0.45);
    color: #fff;
    box-shadow: inset 0 1px 0 rgba(255, 160, 170, 0.18), 0 4px 16px rgba(255, 38, 56, 0.16);
  }
  .tile.rec-live {
    background: linear-gradient(165deg, #ff3447 0%, #c81428 100%);
    border-color: rgba(255, 140, 152, 0.6);
    color: #fff;
    animation: recBreath 2.1s ease-in-out infinite;
  }
  @keyframes recBreath {
    0%, 100% { box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.28), 0 4px 18px rgba(255, 38, 56, 0.36); }
    50% { box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.36), 0 6px 26px rgba(255, 38, 56, 0.62); }
  }
  .tile.paused {
    background: linear-gradient(165deg, rgba(245, 158, 11, 0.24) 0%, rgba(120, 75, 8, 0.22) 100%);
    border-color: rgba(245, 158, 11, 0.62);
    color: #fde68a;
    box-shadow: inset 0 1px 0 rgba(254, 243, 199, 0.18), 0 4px 16px rgba(245, 158, 11, 0.18);
  }
  .tile.disabled { opacity: 0.36; pointer-events: none; filter: grayscale(0.35); }
  .hold-bar {
    position: absolute; left: 0; bottom: 0; height: 2.5px; width: 0%;
    background: linear-gradient(90deg, var(--accent), #ff7a85);
    box-shadow: 0 0 8px rgba(255, 38, 56, 0.75);
    transition: width 60ms linear;
  }
  .hold-hint { font-size: 9px; color: var(--muted); font-weight: 600; margin-top: -3px; letter-spacing: 0.15px; }

  /* Desktop / Game Mode Switcher */
  .mode-seg {
    display: grid; grid-template-columns: 1fr 1fr; gap: 4px; flex-shrink: 0;
    padding: 3.5px; border-radius: var(--r-md);
    background: #07080c;
    border: 1px solid rgba(255, 255, 255, 0.08);
    box-shadow: inset 0 2px 6px rgba(0, 0, 0, 0.65);
  }
  .mode-btn {
    display: flex; align-items: center; justify-content: center; gap: 7px;
    padding: 7.5px 10px; border: 1px solid transparent; border-radius: 7.5px; cursor: pointer;
    background: transparent; color: var(--muted); font-size: 11.5px; font-weight: 700; letter-spacing: 0.15px;
    transition: background 180ms var(--ease), border-color 180ms var(--ease), color 180ms var(--ease), box-shadow 180ms var(--ease), transform 140ms var(--spring);
  }
  .mode-btn img { width: 14px; height: 14px; object-fit: contain; opacity: 0.6; transition: opacity 180ms ease, transform 180ms var(--spring); }
  .mode-btn:hover { color: var(--text-2); background: rgba(255, 255, 255, 0.04); }
  .mode-btn:active { transform: scale(0.97); }
  .mode-btn.on {
    background: linear-gradient(180deg, rgba(64, 22, 30, 0.96) 0%, rgba(36, 15, 21, 0.98) 100%);
    border-color: rgba(255, 56, 74, 0.5); color: #fff;
    box-shadow: inset 0 1px 0 rgba(255, 160, 170, 0.22), 0 3px 12px rgba(255, 38, 56, 0.22);
  }
  .mode-btn.on img { opacity: 1; transform: scale(1.06); }

  /* Section labels */
  .sec-hd { display: flex; align-items: center; gap: 8px; margin-top: 2px; flex-shrink: 0; }
  .sec-hd img { width: 13.5px; height: 13.5px; object-fit: contain; opacity: 0.8; }
  .sec-hd span {
    font-size: 10px; font-weight: 800; letter-spacing: 1px; text-transform: uppercase;
    color: var(--muted); white-space: nowrap;
  }
  .sec-hd::after {
    content: ""; flex: 1; height: 1px;
    background: linear-gradient(90deg, rgba(255, 255, 255, 0.1), rgba(255, 255, 255, 0.02));
  }

  /* Setting rows */
  .rows { display: flex; flex-direction: column; gap: 6px; }
  .s-row {
    display: flex; align-items: center; justify-content: space-between; gap: 8px;
    min-height: 44px; padding: 6px 8px 6px 12px;
    background: linear-gradient(180deg, rgba(24, 27, 37, 0.88) 0%, rgba(17, 19, 27, 0.94) 100%);
    border: 1px solid var(--line);
    border-radius: var(--r-md);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.04);
    transition: border-color 180ms var(--ease), background 180ms var(--ease);
  }
  .s-row:hover { border-color: rgba(255, 255, 255, 0.13); background: linear-gradient(180deg, rgba(29, 33, 45, 0.92) 0%, rgba(20, 23, 32, 0.96) 100%); }
  .s-left { display: flex; align-items: center; gap: 9px; font-size: 12px; font-weight: 600; color: var(--text-2); }
  .s-left img { width: 15px; height: 15px; object-fit: contain; opacity: 0.88; }

  /* Dropdowns */
  .c-dd { position: relative; }
  .c-btn {
    display: flex; align-items: center; justify-content: space-between; gap: 8px;
    min-width: 150px; padding: 6px 10px; cursor: pointer;
    background: linear-gradient(180deg, #0d1017 0%, #090b10 100%);
    border: 1px solid rgba(255, 255, 255, 0.11); border-radius: var(--r-sm);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.05);
    font-size: 12px; font-weight: 600; color: var(--text);
    transition: border-color 160ms var(--ease), background 160ms var(--ease), box-shadow 160ms var(--ease);
  }
  .c-btn:hover, .c-dd.open .c-btn {
    border-color: var(--accent-line);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.07), 0 0 0 2px rgba(255, 38, 56, 0.12);
  }
  .c-btn .caret { font-size: 9px; color: var(--muted); transition: transform 180ms var(--ease); }
  .c-dd.open .c-btn .caret { transform: rotate(180deg); color: var(--accent-hi); }
  .c-menu {
    position: absolute; right: 0; top: calc(100% + 6px); z-index: 90;
    display: none; flex-direction: column; gap: 2px; min-width: 184px; padding: 5px;
    background: rgba(17, 20, 29, 0.97);
    -webkit-backdrop-filter: blur(18px); backdrop-filter: blur(18px);
    border: 1px solid rgba(255, 255, 255, 0.14); border-radius: var(--r-md);
    box-shadow: 0 16px 36px rgba(0, 0, 0, 0.72), inset 0 1px 0 rgba(255, 255, 255, 0.08);
    transform-origin: top right;
  }
  .c-dd.open .c-menu { display: flex; animation: menuIn 150ms var(--spring); }
  @keyframes menuIn {
    from { opacity: 0; transform: translateY(-6px) scale(0.96); }
    to { opacity: 1; transform: none; }
  }
  .c-opt {
    display: flex; align-items: center; justify-content: space-between;
    padding: 7.5px 9px; border: none; border-radius: var(--r-sm); cursor: pointer;
    background: transparent; color: var(--text-2); font-size: 12px; font-weight: 600; text-align: left;
    transition: background 140ms var(--ease), color 140ms var(--ease), padding-left 140ms var(--ease);
  }
  .c-opt:hover { background: rgba(255, 255, 255, 0.07); color: var(--text); padding-left: 11px; }
  .c-opt.sel { color: #fff; background: rgba(255, 38, 56, 0.1); }
  .c-opt.sel::after {
    content: ""; width: 6px; height: 6px; border-radius: 50%;
    background: var(--accent-hi); box-shadow: 0 0 8px rgba(255, 38, 56, 0.75);
  }

  /* Bitrate */
  .br-wrap { display: flex; align-items: center; gap: 8px; }
  .chip-mini {
    padding: 4px 9px; cursor: pointer;
    background: rgba(255, 255, 255, 0.03); border: 1px solid var(--line-hi); border-radius: var(--r-sm);
    font-size: 10.5px; font-weight: 700; color: var(--muted);
    transition: background 160ms var(--ease), border-color 160ms var(--ease), color 160ms var(--ease), transform 120ms var(--spring);
  }
  .chip-mini:hover { color: var(--text); border-color: rgba(255, 255, 255, 0.24); }
  .chip-mini:active { transform: scale(0.93); }
  .chip-mini.on {
    background: var(--accent-soft); border-color: var(--accent-line); color: #ffb8bf;
    box-shadow: 0 0 10px rgba(255, 38, 56, 0.16);
  }
  .br-wrap input[type=range] {
    -webkit-appearance: none; appearance: none;
    width: 84px; height: 4px; border-radius: 999px;
    background: rgba(255, 255, 255, 0.14); outline: none; cursor: pointer;
  }
  .br-wrap input[type=range]::-webkit-slider-thumb {
    -webkit-appearance: none; appearance: none;
    width: 13px; height: 13px; border-radius: 50%;
    background: var(--accent-hi); border: 2px solid #fff;
    box-shadow: 0 0 8px rgba(255, 38, 56, 0.6);
    cursor: pointer; transition: transform 140ms var(--spring);
  }
  .br-wrap input[type=range]::-webkit-slider-thumb:hover { transform: scale(1.18); }
  .br-val {
    min-width: 70px; text-align: right;
    font-size: 11.5px; font-weight: 700; color: var(--text); font-variant-numeric: tabular-nums;
  }

  /* Audio cards */
  .audio-grid { display: grid; grid-template-columns: 1fr 1fr; gap: 7px; }
  .a-card {
    display: flex; align-items: center; justify-content: space-between; gap: 6px;
    padding: 8.5px 9px 8.5px 10px;
    background: linear-gradient(180deg, rgba(24, 27, 37, 0.88) 0%, rgba(17, 19, 27, 0.94) 100%);
    border: 1px solid var(--line); border-radius: var(--r-md);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.04);
    transition: border-color 180ms var(--ease);
  }
  .a-card:hover { border-color: rgba(255, 255, 255, 0.14); }
  .a-left { display: flex; align-items: center; gap: 7px; min-width: 0; font-size: 11.5px; font-weight: 600; color: var(--text-2); }
  .a-left img { width: 15px; height: 15px; object-fit: contain; opacity: 0.88; }
  .pill-sw {
    display: inline-flex; align-items: center; gap: 6px;
    padding: 3px 4px 3px 8px; cursor: pointer;
    background: rgba(255, 255, 255, 0.05); border: 1px solid var(--line-hi); border-radius: 999px;
    font-size: 10px; font-weight: 800; letter-spacing: 0.4px; color: var(--muted);
    transition: background 180ms var(--ease), border-color 180ms var(--ease), color 180ms var(--ease), transform 120ms var(--spring);
  }
  .pill-sw:active { transform: scale(0.93); }
  .pill-sw .sw-dot { width: 8px; height: 8px; border-radius: 50%; background: #6b7280; transition: background 180ms ease, box-shadow 180ms ease; }
  .pill-sw.on { background: rgba(34, 197, 94, 0.16); border-color: rgba(34, 197, 94, 0.55); color: #86efac; }
  .pill-sw.on .sw-dot { background: var(--green); box-shadow: 0 0 8px rgba(34, 197, 94, 0.65); }

  /* Compact Game Capture Bar & Sub-view */
  .gc-bar {
    display: flex; align-items: center; justify-content: space-between; gap: 8px;
    padding: 8.5px 10px;
    background: linear-gradient(180deg, rgba(24, 27, 37, 0.9) 0%, rgba(17, 19, 27, 0.96) 100%);
    border: 1px solid var(--line-hi); border-radius: var(--r-md);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.05);
  }
  .gc-info { display: flex; flex-direction: column; gap: 2px; min-width: 0; flex: 1; }
  .gc-title-row { display: flex; align-items: center; gap: 7px; font-size: 12px; font-weight: 600; color: var(--text); }
  .gc-dot { width: 7px; height: 7px; border-radius: 50%; background: #6b7280; flex-shrink: 0; }
  .gc-dot.hooked { background: var(--green); box-shadow: 0 0 0 3px rgba(34, 197, 94, 0.2), 0 0 8px rgba(34, 197, 94, 0.5); }
  .gc-dot.detected { background: var(--amber); box-shadow: 0 0 0 3px rgba(245, 158, 11, 0.16); }
  .gc-sub { font-size: 10.5px; color: var(--muted); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .mini-btn {
    padding: 5px 10px; border-radius: var(--r-sm); cursor: pointer; flex-shrink: 0;
    background: linear-gradient(180deg, #161924 0%, #0d1017 100%);
    border: 1px solid var(--line-hi);
    font-size: 11px; font-weight: 600; color: var(--text-2);
    transition: border-color 150ms var(--ease), color 150ms var(--ease), background 150ms var(--ease), transform 120ms var(--spring);
  }
  .mini-btn:hover { border-color: var(--accent-line); color: var(--text); background: var(--surface-hi); transform: translateY(-1px); }
  .mini-btn:active { transform: scale(0.94); }
  .mini-btn.danger:hover { border-color: var(--accent); color: #ffb3ba; background: var(--accent-soft); }

  /* Games Sub-view */
  .sub-top { display: flex; align-items: center; justify-content: space-between; gap: 8px; flex-shrink: 0; }
  .sub-title { font-size: 13px; font-weight: 700; color: var(--text); }
  .add-row { display: flex; align-items: center; gap: 6px; }
  .txt-in {
    flex: 1; min-width: 0; padding: 6.5px 10px; border-radius: var(--r-sm);
    background: #0a0c11; border: 1px solid var(--line-hi);
    font: inherit; font-size: 11.5px; color: var(--text); outline: none;
    transition: border-color 150ms ease, box-shadow 150ms ease;
  }
  .txt-in:focus { border-color: var(--accent-line); box-shadow: 0 0 0 2px rgba(255, 38, 56, 0.14); }
  .item-list { display: flex; flex-direction: column; gap: 5px; }
  .item-row {
    display: flex; align-items: center; justify-content: space-between; gap: 8px;
    padding: 7.5px 9.5px;
    background: linear-gradient(180deg, rgba(24, 27, 37, 0.88) 0%, rgba(17, 19, 27, 0.94) 100%);
    border: 1px solid var(--line); border-radius: var(--r-md);
  }
  .item-main { display: flex; flex-direction: column; gap: 1px; min-width: 0; flex: 1; }
  .item-name { font-size: 11.5px; font-weight: 600; color: var(--text); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .item-meta { font-size: 10px; color: var(--muted); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .empty-note {
    padding: 11px; text-align: center; font-size: 11px; color: var(--muted);
    background: rgba(20, 23, 32, 0.55); border: 1px dashed var(--line-hi); border-radius: var(--r-md);
  }
  .target-preview { border: 1px solid var(--line); border-radius: var(--r-md); overflow: hidden; background: #000; }
  .target-preview img { width: 100%; height: 150px; object-fit: cover; display: none; }
  .target-preview-txt { padding: 10px 11px; font-size: 11px; color: var(--muted); line-height: 1.45; }
  #advanced { flex:none; border:1px solid var(--accent-line); border-radius:12px; padding:11px; }
  #advanced summary { cursor:pointer; font-weight:650; font-size:13px; color:var(--text); }
  #advanced[open] summary { margin-bottom:7px; }
  #advanced .s-row { padding:7px 9px; min-height:36px; }
  #advanced select { color-scheme:dark; background:#171b26; color:#eff2fa; border:1px solid #353948;
    border-radius:6px; padding:5px; font:inherit; font-size:12px; width:49%; }
  #advanced :disabled { opacity:.52; cursor:default; }
  #advanced .adv-tools { display:flex; justify-content:space-between; gap:7px; margin:10px 0; }
  #advApply { background:var(--accent); color:white; }
  #advHint { margin-top:8px; }
  #advRows .adv-section { color:var(--muted); font-size:10px; letter-spacing:1px; margin:8px 2px 1px; }
  .hint-note { font-size: 10.5px; color: var(--muted); line-height: 1.5; padding: 2px 2px 0; }
  .target-thumb { width: 74px; height: 42px; object-fit: cover; border-radius: 6px; border: 1px solid var(--line-hi); flex-shrink: 0; display: none; background: #000; }
  .item-row.is-selected { border-color: var(--accent-line); }
  /* Process list rows: real shell icon + plain exe name, like Task Manager. */
  .proc-row { align-items: center; gap: 8px; }
  .proc-icon { width: 16px; height: 16px; object-fit: contain; flex-shrink: 0; image-rendering: auto; }
  .proc-name { flex: 1; min-width: 0; font-size: 11.5px; font-weight: 600; color: var(--text); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .target-card-icon { width: 18px; height: 18px; object-fit: contain; flex-shrink: 0; }
  .select-proc-row {
    display: flex; align-items: center; gap: 8px; width: 100%; padding: 9px 11px; cursor: pointer;
    font: inherit; font-size: 12px; font-weight: 600; color: var(--text);
    background: linear-gradient(180deg, rgba(24, 27, 37, 0.9) 0%, rgba(17, 19, 27, 0.96) 100%);
    border: 1px solid var(--line-hi); border-radius: var(--r-md);
  }
  .select-proc-cur { flex: 1; min-width: 0; text-align: right; font-weight: 500; font-size: 11px; color: var(--muted); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .select-proc-arrow { color: var(--muted); font-size: 10px; flex-shrink: 0; }
  .select-proc { position: relative; }
  /* Cheat-Engine-style popup: floats over the content below instead of
     pushing the layout down when it opens. */
  .process-expand {
    position: absolute; top: calc(100% + 6px); left: 0; right: 0; z-index: 60;
    display: flex; flex-direction: column; gap: 6px;
    max-height: 330px; overflow-y: auto;
    padding: 8px; background: #12141c;
    border: 1px solid var(--line-hi); border-radius: var(--r-md);
    box-shadow: 0 14px 34px rgba(0, 0, 0, 0.55);
  }
  .item-row.clickable { cursor: pointer; }
  .item-row.clickable:hover { border-color: var(--accent-line); }
  .target-card {
    display: flex; align-items: center; gap: 10px; padding: 8px 10px;
    background: linear-gradient(180deg, rgba(24, 27, 37, 0.9) 0%, rgba(17, 19, 27, 0.96) 100%);
    border: 1px solid var(--accent-line); border-radius: var(--r-md);
  }
  .target-card-img { width: 112px; height: 63px; object-fit: cover; border-radius: 6px; border: 1px solid var(--line-hi); background: #000; flex-shrink: 0; display: none; }
  .target-card-info { display: flex; flex-direction: column; gap: 2px; min-width: 0; flex: 1; }
  .target-card-name { font-size: 12px; font-weight: 600; color: var(--text); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }


  /* Recent Recordings */
  .sec-hd-btn {
    margin-left: auto; padding: 2.5px 8px; border-radius: var(--r-sm); cursor: pointer;
    background: rgba(255, 255, 255, 0.03); border: 1px solid var(--line-hi); font-size: 10px; font-weight: 600; color: var(--muted);
    transition: border-color 140ms var(--ease), color 140ms var(--ease), background 140ms var(--ease);
  }
  .sec-hd-btn:hover { border-color: rgba(255, 255, 255, 0.25); color: var(--text); background: rgba(255, 255, 255, 0.06); }
  .rec-list { display: flex; flex-direction: column; gap: 5px; }
  .rec-row {
    display: flex; align-items: center; justify-content: space-between; gap: 6px;
    padding: 7px 8px 7px 10px;
    background: linear-gradient(180deg, rgba(24, 27, 37, 0.88) 0%, rgba(17, 19, 27, 0.94) 100%);
    border: 1px solid var(--line); border-radius: var(--r-md);
    transition: border-color 160ms var(--ease), background 160ms var(--ease);
  }
  .rec-row:hover { border-color: rgba(255, 255, 255, 0.14); background: linear-gradient(180deg, rgba(30, 34, 46, 0.92) 0%, rgba(20, 23, 32, 0.96) 100%); }
  .rec-acts { display: flex; align-items: center; gap: 4px; flex-shrink: 0; }
  .act-xs {
    padding: 4px 7.5px; border-radius: 6px; cursor: pointer;
    background: #0c0e14; border: 1px solid var(--line-hi);
    font-size: 10.5px; font-weight: 600; color: var(--text-2);
    transition: border-color 140ms var(--ease), color 140ms var(--ease), background 140ms var(--ease), transform 120ms var(--spring);
  }
  .act-xs:hover { border-color: var(--accent-line); color: var(--text); background: var(--surface-hi); transform: translateY(-1px); }
  .act-xs:active { transform: scale(0.93); }
  .act-xs.del:hover { border-color: var(--accent); color: #ffb3ba; background: var(--accent-soft); }

  /* Hotkey buttons */
  .hk-btn {
    min-width: 112px; padding: 5px 10px; cursor: pointer;
    background: linear-gradient(180deg, #161923 0%, #0c0e14 100%);
    border: 1px solid rgba(255, 255, 255, 0.13); border-radius: var(--r-sm);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.06), 0 2px 0 #050608;
    font-size: 11px; font-weight: 700; letter-spacing: 0.4px; color: var(--text); text-align: center;
    transition: border-color 150ms var(--ease), transform 120ms var(--spring), box-shadow 160ms var(--ease);
  }
  .hk-btn:hover { border-color: var(--accent-line); transform: translateY(-1px); }
  .hk-btn:active { transform: translateY(1px); box-shadow: none; }
  .hk-btn.listening {
    border-color: var(--accent-hi); background: var(--accent-soft); color: #ffd4d8;
    animation: recBreath 1.2s ease-in-out infinite;
  }

  .folder-btn {
    display: flex; align-items: center; justify-content: center; gap: 8px;
    width: 100%; padding: 10px; cursor: pointer;
    background: linear-gradient(180deg, rgba(24, 27, 37, 0.92) 0%, rgba(16, 18, 26, 0.96) 100%);
    border: 1px solid var(--line-hi); border-radius: var(--r-md);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.05);
    font-size: 12px; font-weight: 600; color: var(--text-2);
    transition: color 160ms var(--ease), border-color 160ms var(--ease), background 160ms var(--ease), transform 140ms var(--spring);
  }
  .folder-btn:hover {
    color: var(--text); border-color: var(--accent-line);
    background: linear-gradient(180deg, rgba(34, 38, 52, 0.96) 0%, rgba(20, 23, 32, 0.98) 100%);
    transform: translateY(-1px);
  }
  .folder-btn:active { transform: scale(0.98); }
  .folder-btn img { width: 15px; height: 15px; object-fit: contain; }

  /* Toast: floats above the footer, does not shift layout */
  .toast-bar {
    position: absolute; left: 14px; right: 14px; bottom: 66px; z-index: 50;
    display: flex; align-items: center; padding: 9px 12px;
    background: rgba(18, 21, 30, 0.96);
    -webkit-backdrop-filter: blur(16px); backdrop-filter: blur(16px);
    border: 1px solid var(--accent-line); border-radius: var(--r-md);
    font-size: 11.5px; font-weight: 600; color: var(--text);
    box-shadow: 0 14px 32px rgba(0, 0, 0, 0.65), inset 0 1px 0 rgba(255, 255, 255, 0.08);
    opacity: 0; transform: translateY(8px) scale(0.98); pointer-events: none;
    transition: opacity 200ms var(--ease), transform 200ms var(--spring);
  }
  .toast-bar.show { opacity: 1; transform: none; }

  /* Footer */
  .foot {
    position: relative;
    display: flex; align-items: center; justify-content: space-between; gap: 8px;
    padding-top: 12px; flex-shrink: 0;
  }
  .foot::before {
    content: ""; position: absolute; left: 0; right: 0; top: 0; height: 1px;
    background: linear-gradient(90deg, rgba(255, 255, 255, 0.09), rgba(255, 255, 255, 0.03));
  }
  .ready-pill {
    display: inline-flex; align-items: center; gap: 6.5px; flex-shrink: 0;
    padding: 4.5px 9.5px; border-radius: var(--r-sm);
    background: linear-gradient(180deg, rgba(24, 28, 38, 0.95), rgba(14, 16, 23, 0.98));
    border: 1px solid var(--line-hi);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.06);
    font-size: 10.5px; font-weight: 700; letter-spacing: 0.35px; color: var(--text-2);
    font-variant-numeric: tabular-nums; white-space: nowrap;
  }
  .ready-dot { width: 8px; height: 8px; border-radius: 50%; background: #6b7280; transition: background 200ms ease, box-shadow 200ms ease; }
  .ready-pill.on .ready-dot { background: var(--green); box-shadow: 0 0 0 3px rgba(34, 197, 94, 0.2), 0 0 8px rgba(34, 197, 94, 0.55); }
  .ready-pill.init .ready-dot { background: var(--amber); box-shadow: 0 0 0 3px rgba(245, 158, 11, 0.16); animation: pulse 1.2s ease-in-out infinite; }
  .ready-pill.err { border-color: rgba(255, 38, 56, 0.52); color: #ffb3ba; }
  .ready-pill.err .ready-dot { background: var(--accent); box-shadow: 0 0 0 3px rgba(255, 38, 56, 0.2); }
  .ready-pill.rec { border-color: var(--accent-line); color: #ffd6da; }
  .ready-pill.rec .ready-dot { background: var(--accent-hi); box-shadow: 0 0 0 3px rgba(255, 38, 56, 0.24), 0 0 10px rgba(255, 38, 56, 0.65); animation: pulse 1.2s ease-in-out infinite; }
  .ready-pill.paused { border-color: rgba(245, 158, 11, 0.55); color: #fde68a; }
  .ready-pill.paused .ready-dot { background: var(--amber); box-shadow: 0 0 0 3px rgba(245, 158, 11, 0.2); }
  @keyframes pulse { 50% { opacity: 0.35; } }
  .foot-keys {
    min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap;
    font-size: 10.5px; font-weight: 600; color: var(--muted);
  }

  @media (prefers-reduced-motion: reduce) {
    *, *::before, *::after { animation: none !important; transition: none !important; }
  }
#viewCapture{gap:9px}
#viewCapture>*{flex-shrink:0}
.tile{border-radius:13px;gap:4px;transition:background .2s,transform .18s,border-color .2s}
.tile small,.media small{font:500 10px 'Segoe UI';color:#a1abc0}
.tile:disabled{opacity:.48;cursor:default}
#ovTileReplay.buffer{border-color:#2aca9a77;background:linear-gradient(140deg,#163632,#111c23)}
.buffer #loopState{color:#5cebbe}
.audio-grid{display:flex;flex-direction:column;gap:5px}
.audio-grid .a-card:last-child{order:-1}
.audio-grid .a-card{padding:6px 10px;min-height:34px}
#library{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:10px}
.media,.allBtn,#gameFilter{background:#151924;color:#f3f6ff;border:1px solid #ffffff12;border-radius:10px;cursor:pointer;transition:.18s ease}
.media{display:flex;align-items:center;text-align:left;min-width:0;padding:4px;gap:10px}
.media:hover,.allBtn:hover{background:#222636;border-color:#ff526577;transform:translateY(-1px)}
.media b,.media small{display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;max-width:100%}
.media b{font-size:12px;margin-bottom:2px}
.pic{display:grid;place-items:center;width:66px;aspect-ratio:16/9;border-radius:7px;background:linear-gradient(130deg,#393348,#1e2536) center/cover;color:white;text-shadow:0 1px 5px #000;flex:none}
#library .media{flex-direction:column;align-items:stretch;gap:6px;padding:6px 6px 9px}
#library .pic{width:100%}
.allBtn,#gameFilter{padding:10px 14px;font:600 12px 'Segoe UI'}
.allBtn span{float:right;color:#ff6370}
#gameFilter{width:100%;color-scheme:dark}
#viewCapture .tile-lbl{font-size:11px}
@media(prefers-reduced-motion:reduce){*{transition:none!important}}
#autoRules .s-left{font-size:12px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;display:block}
#autoRules .hint-note{padding:5px 10px 10px;line-height:1.5}
#autoRules .sec-hd{padding:8px 10px}
#gameTools{display:flex;align-items:center;gap:6px}
#gameTools span{margin-right:auto}
#manualRow{display:flex;gap:6px;padding:4px 10px}
#gameName{flex:1;min-width:0}
#autoGameRows{max-height:185px;overflow-y:auto}
#autoGameRows small{color:var(--muted);display:block;font-size:10px}
#autoGameRows .mini-btn{font-size:10px;padding:4px 6px;margin-left:auto}
#viewSettings{overflow:hidden;padding:4px 2px;gap:10px;font-size:13px}
#viewSettings [hidden]{display:none!important}
.prefTop{display:flex;align-items:center;gap:11px;font-size:18px;letter-spacing:-.4px}
#prefBack{cursor:pointer;background:#ffffff09;border:1px solid #ffffff14;border-radius:9px;width:32px;height:32px}
#prefBody{overflow:auto;min-height:0;scrollbar-width:thin;scrollbar-color:#30323a transparent;padding:1px 3px 8px 0}
#prefIndex{display:grid;gap:6px}
.prefLink{display:flex;align-items:center;gap:13px;width:100%;text-align:left;padding:12px 14px;background:#ffffff05;border:1px solid #ffffff0f;border-radius:12px;cursor:pointer;transition:background .14s}
.prefLink:hover,#prefBack:hover{background:#ffffff0e}
.prefLink svg{width:19px;height:19px;stroke:#c4cad6;fill:none;stroke-width:1.7;stroke-linecap:round;stroke-linejoin:round}
.prefLink:hover svg{stroke:#ff6174}
.prefLink span{flex:1;font-weight:600}
.prefLink small{display:block;color:#939baa;font-size:11.5px;font-weight:400;margin-top:3px}
.prefLink:after{content:"›";color:#77808e;font-size:19px}
#viewSettings p,#advHint,#estimate{line-height:1.55;color:#a4abba;font-size:12px;margin:10px 4px}
#viewSettings h4{color:#aeb4c1;font-size:11px;text-transform:uppercase;letter-spacing:.09em;margin:16px 3px 8px}
#viewSettings .s-row{padding:11px 12px;gap:8px;min-height:46px;font-size:12.5px}
#viewSettings select{color-scheme:dark;min-width:90px;max-width:58%;padding:6px;background:#1a1d25;color:#eef1f7;border:1px solid #ffffff14;border-radius:7px;font:inherit}
#viewSettings input{accent-color:#f6465d;width:110px}
#viewSettings .s-row:has(input) span{margin-right:auto}
#viewSettings .flag{appearance:none;position:relative;cursor:pointer;width:35px;height:20px;background:#383d47;border-radius:10px;margin:0;transition:background .14s}
#viewSettings .flag:checked{background:#e93650}
.flag:after{content:"";position:absolute;top:3px;left:3px;background:white;width:14px;height:14px;border-radius:50%;transition:transform .14s}
.flag:checked:after{transform:translateX(15px)}
#viewSettings :disabled{opacity:.55;cursor:default}
#viewSettings #advanced{margin-top:12px;border-color:#ffffff18}
#prefBar{border-top:1px solid #ffffff14;flex:none}
#prefActions,.pathTools{display:flex;gap:8px;justify-content:flex-end}
#viewSettings #advApply{background:#d62942;border-color:#ef4159;color:white}
#estimate,.dirBox{background:#ffffff06;border:1px solid #ffffff10;border-radius:12px;margin:10px 0;padding:13px;overflow-wrap:anywhere}
#autoGameRows{max-height:none}
@media(prefers-reduced-motion:no-preference){#prefBody section:not([hidden]),#prefIndex:not([hidden]){animation:prefIn .18s ease-out}}
@keyframes prefIn{from{transform:translateX(9px);opacity:0}to{transform:none;opacity:1}}
#pref-audio input[type=range]{flex:1;min-width:0;accent-color:#f53e55;cursor:pointer;height:18px;margin:0}
#pref-audio .gainRow span{min-width:98px;font-variant-numeric:tabular-nums}
.levelLine{display:flex;align-items:center;gap:9px;padding:9px 5px 0;font:11px Consolas,monospace;color:#bdc6d7}
.levelLine output{width:72px;text-align:right}
.levelStrip{flex:1;position:relative;background:#303642;border-radius:3px;overflow:hidden;height:9px}
.levelStrip i{position:absolute;inset:0;background:linear-gradient(90deg,#22c995,#62e197 69%,#ffcf55 70% 89%,#ff445b 90%);clip-path:inset(0 100% 0 0);transition:clip-path 55ms linear}
.levelStrip:after{content:"";position:absolute;inset:0;background:repeating-linear-gradient(90deg,transparent 0 5px,#191d25 5px 7px)}
.levelScale{display:flex;justify-content:space-between;margin:4px 85px 0 5px;font:10px Consolas,monospace;color:#929bae}
#btnSettingsToggle.hasUpdate{position:relative}
#btnSettingsToggle.hasUpdate:after{content:"";position:absolute;top:2px;right:2px;background:#ff435e;width:7px;height:7px;border-radius:50%;box-shadow:0 0 0 2px #14151a}
#updateNotes{white-space:pre-wrap;overflow-wrap:anywhere;max-height:148px;overflow:auto}
#updateAction{background:#d62942;border-color:#ed4156;color:white}
#pref-updates button:disabled{opacity:.45;cursor:default}
#generalAdvanced{margin-top:14px;border:1px solid #ffffff18;border-radius:12px;padding:12px}
#generalAdvanced summary{font-weight:600;cursor:pointer}
#generalAdvanced[open] summary{margin-bottom:10px}
#generalAdvanced button{flex:none}
</style>
</head>
<body>
<div class="drawer anim-closed" id="ovDrawer">
  <div class="head">
    <div class="brand">
      <img src="{{LOGO}}" alt="RB" />
      <div class="brand-title">Replay<span>Byte</span></div>
    </div>
    <div class="head-right">
      <div class="hk-pill" id="ovHotkeyPill">ALT + Z</div>
      <button class="icon-btn" id="btnSettingsToggle" onclick="toggleSettingsView()" title="Settings &amp; Shortcuts">
        <img src="{{SETTINGS}}" alt="Settings" />
      </button>
    </div>
  </div>

  <div class="view-wrap">
    <!-- CAPTURE VIEW -->
    <div class="view" id="viewCapture">
      <div class="tiles">
        <button class="tile active" id="ovTileRec" onclick="send({cmd:'toggle_record'})">
          <img src="{{REC}}" alt="" />
          <div class="tile-lbl" id="ovRecLbl">Record</div><small id="recKey"></small>
        </button>
        <button class="tile" id="ovTileReplay"><img src="{{REPLAY}}"><div class="tile-lbl">Replay</div><small id="loopState">OFF</small></button>
        <button class="tile" id="saveClip" onclick="send({cmd:'save_replay'})">
        <svg width="23" height="23" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M4 15v4a2 2 0 002 2h12a2 2 0 002-2v-4M12 3v12m-5-5 5 5 5-5"/></svg>
        <div class="tile-lbl">Save Clip</div><small id="clipKey"></small></button>
        <button class="tile" id="ovTileShot" title="Hold for one second to select a region">
          <img src="{{SHOT}}" alt="" />
          <div class="tile-lbl">Screenshot</div><small id="shotKey"></small>

          <div class="hold-bar" id="shotHoldBar"></div>
        </button>
      </div>

      <div class="audio-grid">
        <div class="a-card">
          <div class="a-left"><img src="{{AUDIO}}" /><span>System Audio</span></div>
          <button class="pill-sw on" id="ovSys" onclick="toggleAudio('SystemAudio',this)"><span id="ovSysTxt">ON</span><span class="sw-dot"></span></button>
        </div>
        <div class="a-card">
          <div class="a-left"><img src="{{MIC}}" /><span>Microphone</span></div>
          <button class="pill-sw" id="ovMic" onclick="toggleAudio('Microphone',this)"><span id="ovMicTxt">OFF</span><span class="sw-dot"></span></button>
        </div>
      </div>

      <div class="mode-seg" role="tablist" aria-label="Capture Mode">
        <button class="mode-btn on" id="btnModeDesktop" onclick="setCaptureMode('desktop')">
          <img src="{{MON}}" alt="" /><span>Desktop</span>
        </button>
        <button class="mode-btn" id="btnModeGame" onclick="setCaptureMode('game')">
          <img src="{{CAM}}" alt="" /><span>Game</span>
        </button>
      </div>

      <div class="gc-bar" id="activeGameBar" style="display:none">
        <div class="gc-info">
          <div class="gc-title-row"><span class="gc-dot" id="agDot"></span><span id="agText">Waiting for game...</span></div>
        </div>
      </div>



      <div class="sec-hd"><img src="{{FOLDER}}"><span>Gallery</span><button class="sec-hd-btn" onclick="send({cmd:'refresh_recordings'})">Refresh</button></div>
      <div class="rec-list" id="recentList"></div>
      <button class="allBtn" onclick="gallery(true)">All Recordings <span>→</span></button>
    </div>
    <div class="view hidden-right" id="viewGallery">
      <div class="sub-top"><div class="sub-title">Gallery</div><button class="mini-btn" onclick="gallery(false)">← Back</button></div>
      <select id="gameFilter" onchange="drawMedia()"><option value="">All Recordings</option></select>
      <div id="library"></div>
    </div>
    <div class="view hidden-right" id="viewSettings">
      <div class="prefTop"><button id="prefBack" onclick="prefBack()" aria-label="Back">←</button><strong id="prefTitle">Settings</strong></div>
      <div id="prefBody">
        <div id="prefIndex"></div>
        <section id="pref-recording" hidden>
          <div class="rows" id="videoRows"><label class="s-row">Preset<select id="preset"><option value="custom">Custom</option><option value="performance">Performance</option><option value="balanced">Balanced</option><option value="quality">Quality</option></select></label></div>
          <details id="advanced"><summary>Advanced encoding</summary><div id="advRows"></div></details>
          <p>Auto selects a compatible encoder. Select a specific encoder to tune its hardware preset.</p>
        </section>
        <section id="pref-replay" hidden><div class="rows" id="replayRows"></div><div id="estimate"></div><p>No limit keeps the selected clip length. Longer clips and higher bitrates use more RAM. Actual clip length varies with bitrate and keyframes.</p></section>
        <section id="pref-games" hidden>      <div class="rows" id="autoRules">
        <div class="s-row"><div class="s-left">Auto replay · Fullscreen games</div>
          <button id="autoFull" class="pill-sw">OFF</button></div>
        <div class="hint-note">Only saved games can start replay. Scan while a game is running, or add its .exe manually.</div>
        <div class="sec-hd" id="gameTools"><span>Games</span>
          <button class="mini-btn" onclick="send({cmd:'scan_replay_games'})">Scan</button>
          <button class="mini-btn" onclick="manualMenu()">+ Manual Add</button>
        </div>
        <div id="manualPanel" hidden>
          <form id="manualRow" onsubmit="addReplayGame();return false">
            <input id="gameName" class="txt-in" placeholder="FiveM.exe" maxlength="240" aria-label="Game executable name" required>
            <button type="submit" class="mini-btn">Add</button>
            <button type="button" class="mini-btn" onclick="send({cmd:'manual_replay_game',browse:'yes'})">Browse</button>
          </form>
          <div class="hint-note">For FiveM, enter FiveM.exe once. Versioned GTA processes use the same switch.</div>
        </div>
        <div id="autoGameRows"></div>
      </div>
<p>Game rules save immediately. Closing the game stops auto replay silently.</p></section>
        <section id="pref-audio" hidden>
          <h4>System audio</h4><div class="rows" id="systemRows"></div>
          <div class="levelLine"><div class="levelStrip"><i id="systemGainBar"></i></div><output id="systemGainDb">—</output></div>
          <div class="levelScale"><span>−60</span><span>−48</span><span>−36</span><span>−24</span><span>−12</span><span>0</span></div>
          <h4>Microphone</h4><div class="rows" id="micRows"></div>
          <div class="levelLine"><div class="levelStrip"><i id="micGainBar"></i></div><output id="micGainDb">—</output></div>
          <div class="levelScale"><span>−60</span><span>−48</span><span>−36</span><span>−24</span><span>−12</span><span>0</span></div>
          <p>Live device peaks with volume preview. Red means near clipping. Apply to save.</p><h4>Encoding</h4><div class="rows" id="audioRows"></div>
        </section>
        <section id="pref-keys" hidden>      <div class="rows">
        <div class="s-row">
          <div class="s-left"><span>Record Start / Stop</span></div>
          <button class="hk-btn" data-hk="start_stop" id="hkBtnRec" onclick="beginBind('start_stop',this)">F9</button>
        </div>
        <div class="s-row">
          <div class="s-left"><span>Toggle Overlay</span></div>
          <button class="hk-btn" data-hk="side_overlay" id="hkBtnOv" onclick="beginBind('side_overlay',this)">ALT+Z</button>
        </div>
        <div class="s-row">
          <div class="s-left"><span>Save Instant Replay</span></div>
          <button class="hk-btn" data-hk="save_replay" id="hkBtnRep" onclick="beginBind('save_replay',this)">ALT+F10</button>
        </div>
        <div class="s-row">
          <div class="s-left"><span>Full Screenshot</span></div>
          <button class="hk-btn" data-hk="screenshot" id="hkBtnShot" onclick="beginBind('screenshot',this)">CTRL+0</button>
        </div>
        <div class="s-row">
          <div class="s-left"><span>Region Screenshot</span></div>
          <button class="hk-btn" data-hk="region_screenshot" id="hkBtnReg" onclick="beginBind('region_screenshot',this)">CTRL+SHIFT+S</button>
        </div>
      </div>


          <div class="s-row">Replay on / off<button class="hk-btn" data-hk="toggle_replay" id="hkToggle" onclick="beginBind('toggle_replay',this)">Unassigned</button></div>
          <p>Select a shortcut, then press your keys. Esc cancels.</p>
          <button class="mini-btn" id="resetKeys">Reset shortcuts</button>
        </section>
        <section id="pref-alerts" hidden><div class="rows" id="alertRows"></div><p>Save failures always appear. Performance warnings are optional.</p></section>
        <section id="pref-storage" hidden><div id="paths"></div></section>
        <section id="pref-updates" hidden>
          <h4 id="updateVersion">ReplayByte</h4>
          <div class="rows">
            <div class="s-row"><span>Stable releases</span><button class="mini-btn" id="stableCheck">Check for updates</button></div>
            <label class="s-row"><span>Automatic update checks</span><input id="updateAuto" class="flag" type="checkbox"></label>
          </div>
          <p>Checks for stable releases once a day. Downloads start only when you choose.</p>
          <div class="rows"><div class="s-row" id="updateStatus" role="status"></div></div>
          <p id="updateNotes"></p>
          <button class="mini-btn" id="updateAction" hidden></button>
          <p id="installHint" hidden>Save your changes first. ReplayByte will close and open the setup wizard.</p>
          <h4>Beta testing</h4>
          <button class="mini-btn" id="betaCheck">Check for beta releases</button>
          <p>Manual only. Preview builds may be unstable. This never changes automatic checks.</p>
        </section>
        <section id="pref-general" hidden>
          <div class="rows" id="generalRows"><div class="s-row">Start with Windows<button id="startup" class="mini-btn">Check</button></div></div>
          <p>Windows startup uses the tray preference and changes immediately. Alt+Z always hides the drawer.</p>
          <details id="generalAdvanced">
            <summary>Advanced</summary>
          <label class="s-row"><span>Separate audio tracks</span><input type="checkbox" class="flag" id="splitAudio"></label>
          <div class="rows" id="trackRows"></div>
          <p>Off mixes both sources on Track 1. Separate audio tracks let you edit each source independently. Most players play one track at a time.</p>
            <div class="rows">
              <div class="s-row">Open config.ini<button class="mini-btn" onclick="send({cmd:'open_config'})">Open</button></div>
              <div class="s-row"><span id="serviceText">Elevation service</span><button class="mini-btn" id="serviceBtn" disabled>Install</button></div>
              <div class="s-row">Always request administrator privileges<button class="mini-btn" id="adminBtn" disabled>Off</button></div>
            </div>
            <p>Administrator privileges apply on the next launch. Service changes may require Windows approval.</p>
          </details>
          <h4>About</h4><div class="rows"><div class="s-row"><span id="version">ReplayByte</span></div></div>
          <p>ReplayByte by Byte · Developer Pranav</p>
          <h4>Defaults</h4><button id="advReset" class="mini-btn">Reset settings</button>
          <p>Restores recording, audio, replay, alerts and shortcuts on Apply. Keeps folders, game rules and Windows startup.</p>
        </section>
      </div>
      <div id="prefBar" hidden><div id="advHint" role="status"></div><div id="prefActions"><button class="mini-btn" id="advCancel">Cancel</button><button class="mini-btn" id="advApply">Apply changes</button></div></div>
    </div>
  </div>

  <div class="toast-bar" id="ovToast"><span id="ovToastTxt"></span></div>

  <div class="foot">
    <div class="ready-pill init" id="ovReadyPill" title="Initializing recorder..."><span id="ovStatusLbl">Status :</span><span class="ready-dot"></span><span id="ovStateTxt"></span></div>
    <div class="foot-keys" id="ovFootKeys">F9 Rec &middot; Alt+F10 Clip &middot; Ctrl+0 Shot</div>
  </div>
</div>

<script>
const send = (obj) => window.chrome?.webview?.postMessage(obj);
const advFields = [
  ["size", "Resolution", "native|720p|1080p|1440p|2160p", "videoRows"],
  ["fps", "Frame rate", "original|24|30|60|90|120|144|240", "videoRows"],
  ["br", "Bitrate", "auto|3Mbps|5Mbps|8Mbps|12Mbps|15Mbps|20Mbps|30Mbps|50Mbps|80Mbps", "videoRows"],
  ["encoder", "Encoder", "auto|h264_auto|hevc_auto|av1_auto|h264_qsv|hevc_qsv|av1_qsv|h264_nvenc|hevc_nvenc|av1_nvenc|h264_amf|hevc_amf|av1_amf", "videoRows"],
  ["container", "File format", "mkv|mp4", "videoRows"],
  ["rate", "Rate control", "VBR|CBR", "advRows"],
  ["peak", "Peak bitrate", "auto|5Mbps|8Mbps|12Mbps|20Mbps|30Mbps|50Mbps|80Mbps|120Mbps", "advRows"],
  ["gop", "Keyframes (sec)", "2|1|3|4|5", "advRows"],
  ["bf", "B-frames", "0|1|2|3|4", "advRows"],
  ["depth", "Bit depth", "auto|8|10", "advRows"],
  ["priority", "GPU priority", "0|-2|-1|1|2", "advRows"],
  ["speed", "Quick Sync preset", "veryfast|faster|fast|medium|slow|slower|veryslow", "advRows"],
  ["nvPreset", "NVENC preset", "p4|p1|p2|p3|p5|p6|p7", "advRows"],
  ["amfPreset", "AMF preset", "balanced|speed|quality|high_quality", "advRows"],
  ["seconds", "Clip length", "30|15|60|120|180|300", "replayRows"],
  ["ram", "Memory limit", "0|128|160|192|256|384|512|1024", "replayRows"],
  ["sysDevice", "Device", "@default", "systemRows"],
  ["systemGain", "Volume", "100", "systemRows"],
  ["sysTrack", "System track", "1|2|3|4", "trackRows"],
  ["micDevice", "Device", "@default", "micRows"],
  ["micGain", "Volume", "100", "micRows"],
  ["micTrack", "Mic track", "1|2|3|4", "trackRows"],
  ["audio", "Audio codec", "flac|aac|opus", "audioRows"],
  ["audioRate", "Audio (kbps)", "320|128|160|192|256", "audioRows"],
  ["recordAlerts", "Recording start & save", "true|false", "alertRows"],
  ["recordDot", "Recording dot", "true|false", "alertRows"],
  ["replayAlerts", "Replay on / off", "true|false", "alertRows"],
  ["clipAlerts", "Clip saved", "true|false", "alertRows"],
  ["shotAlerts", "Screenshot saved", "true|false", "alertRows"],
  ["perfWarnings", "Performance warnings", "false|true", "alertRows"],
  ["sounds", "Notification sounds", "false|true", "alertRows"],
  ["minTray", "Minimize to tray on close", "true|false", "generalRows"]
];
const byId=id=>document.getElementById(id);
const adv={}, pending={}, rows={}, summaries={};
let latestAdv={},advBusy=false,page='',smartRate=0;
const shortcuts={start_stop:'F3',toggle_replay:'none',save_replay:'F2',side_overlay:'ALT+Z',screenshot:'CTRL+0',region_screenshot:'CTRL+SHIFT+S'};
const sections=[
 ['recording','Recording','Resolution, FPS and encoding','M3 5h12v14H3z M15 10l6-4v12l-6-4z'],
 ['replay','Instant Replay','Clip length and memory','M3 10a9 9 0 1 1 1 7 M3 4v6h6 M12 7v5l4 2'],
 ['games','Games','Auto replay and game list','M7 6h10q3 0 4 5l1 6q0 4-4 1l-3-3H9l-3 3q-4 3-4-1l1-6q1-5 4-5 M6 11h4M8 9v4M16 11h.1M18 9h.1'],
 ['audio','Audio','Microphone and system audio','M9 5a3 3 0 0 1 6 0v7a3 3 0 0 1-6 0z M5 11a7 7 0 0 0 14 0M12 18v4M9 22h6'],
 ['keys','Shortcuts','Customize hotkeys','M2 5h20v14H2z M6 9h.1M10 9h.1M14 9h.1M18 9h.1M8 15h8'],
 ['alerts','Notifications','Badges, sounds and warnings','M4 17h16l-2-4V9a6 6 0 0 0-12 0v4z M10 20q2 3 4 0'],
 ['storage','Storage','Folders and free space','M2 5h7l2 2h11v13H2z M2 10h20'],
 ['general','General','Startup and defaults','M3 7h7m4 0h7M3 17h11m4 0h3M14 7a2 2 0 1 1-4 0a2 2 0 1 1 4 0M18 17a2 2 0 1 1-4 0a2 2 0 1 1 4 0'],
 ['updates','Updates','Stable releases and beta testing','M12 3v12m-5-5 5 5 5-5M4 16v4h16v-4']
];
for(const [id,name,hint,path] of sections){
 const b=document.createElement('button');b.className='prefLink';
 b.innerHTML='<svg viewBox="0 0 24 24" aria-hidden="true"><path d="'+path+'"/></svg><span>'+name+'<small>'+hint+'</small></span>';
 summaries[id]=b.querySelector('small');b.onclick=()=>prefPage(id);byId('prefIndex').appendChild(b);
}
function showUpdates(u){
 byId('btnSettingsToggle').classList.toggle('hasUpdate',u.available);
 summaries.updates.textContent=u.available?'Stable update available':'Stable releases and beta testing';
 byId('updateVersion').textContent='ReplayByte v'+u.current+' · Build '+u.build;
 byId('updateAuto').checked=u.automatic;
 byId('updateStatus').textContent=u.blocked?'Close the game and end capture to update.':u.status+(u.version?' · v'+u.version:'');
 const notes=byId('updateNotes');
 if(notes.textContent!==u.notes)notes.textContent=u.notes;
 for(const id of ['stableCheck','betaCheck'])byId(id).disabled=u.busy||u.blocked;
 const action=byId('updateAction');
 action.hidden=!u.version;
 action.disabled=u.busy||u.blocked||Object.keys(pending).length>0;
 action.textContent=u.ready?'Install and exit':u.version.includes('-beta.')?'Download beta':'Download update';
 action.onclick=()=>send({cmd:'updates',action:u.ready?'install':'download',version:u.version});
 byId('installHint').hidden=!u.ready;
}
byId('stableCheck').onclick=()=>send({cmd:'updates',action:'stable'});
byId('betaCheck').onclick=()=>send({cmd:'updates',action:'beta'});
byId('updateAuto').onchange=e=>send({cmd:'updates',action:'auto',value:e.target.checked?'on':'off'});
let meterKey='',meterPeaks=[-60,-60],meterVisible=true;
function syncMeters(on){
 const sysDevice=valueOfSetting('sysDevice')||'@default',micDevice=valueOfSetting('micDevice')||'@default';
 const key=on&&meterVisible?JSON.stringify([sysDevice,micDevice]):'';
 if(key===meterKey)return;
 meterKey=key;meterPeaks=[-60,-60];
 send({cmd:'audio_meters',state:key?'on':'off',sysDevice,micDevice});
}
function paintLevels(levels){
 if(!meterKey)return;
 ['systemGain','micGain'].forEach((id,i)=>{
  const peak=levels[i],gain=Number(adv[id].value)/100;
  const db=peak>0&&gain>0?20*Math.log10(peak*gain):-Infinity;
  const shown=peak<0||!gain?-60:Math.max(-60,db,meterPeaks[i]-2.5);
  meterPeaks[i]=shown;
  byId(id+'Bar').style.clipPath='inset(0 '+Math.max(0,-shown*100/60)+'% 0 0)';
  byId(id+'Db').textContent=peak<0?'N/A':shown<=-60?'−∞ dB':shown.toFixed(1)+' dB';
 });
}
function prefPage(id){
 if(id!=='audio')syncMeters(false);
 cancelListeningHotkey();page=id;
 byId('prefIndex').hidden=!!page;
 byId('prefTitle').textContent=sections.find(x=>x[0]===page)?.[1]||'Settings';
 for(const [key] of sections)byId('pref-'+key).hidden=page!==key;
 byId('prefBody').scrollTop=0;
 scanRules(page==='games');
 if(['general','audio','storage'].includes(page))send({cmd:'settings_info',page});
 renderAdvanced();
}
function prefBack(){if(page)prefPage('');else toggleSettingsView();}
function receiveInfo(s){
 if(s.info==='folder'){stage(s.key,s.path);return;}
 if(s.info==='audio'){
  if(page==='audio'&&settingsOpen)syncMeters(true);
  for(const key of ['sysDevice','micDevice']){
   const sel=adv[key];sel.replaceChildren(new Option('Windows default','@default'));
   for(const name of s[key])sel.add(new Option(name,name));
  }
 }else if(s.info==='storage'){
  for(const kind of ['videos','shots'])byId(kind+'Free').textContent=(s[kind+'Free']/1073741824).toFixed(1)+' GB free';
 }else if(s.info==='general'){
  byId('version').textContent='ReplayByte '+s.version;
  byId('startup').textContent=s.startup?'On':'Off';
  byId('serviceText').textContent=s.serviceText;
  byId('serviceBtn').textContent=s.service?'Remove':'Install';
  byId('adminBtn').textContent=s.elevated?'On':'Off';
  for(const id of ['startup','adminBtn','serviceBtn'])byId(id).disabled=!!s.setupBusy;
 }
 renderAdvanced();
}
for(const [id,cmd] of [['startup','startup'],['serviceBtn','toggle_service'],['adminBtn','toggle_admin']]){
 byId(id).onclick=()=>{byId(id).disabled=true;send({cmd});};
}
for(const kind of ['videos','shots']){
 const box=document.createElement('div');box.className='dirBox';
 box.innerHTML='<strong>'+(kind==='shots'?'Screenshots':'Recordings')+'</strong><p id="'+kind+'Path"></p><small id="'+kind+'Free"></small><div class="pathTools"><button class="mini-btn">Open</button><button class="mini-btn">Change</button></div>';
 const [open,change]=box.querySelectorAll('button');
 open.onclick=()=>send({cmd:'open_captures_folder',kind});
 change.onclick=()=>send({cmd:'browse_folder',kind});
 byId('paths').appendChild(box);
}
const pretty={auto:'Auto',original:'Original',native:'Original',h264_auto:'H.264 · Auto',hevc_auto:'HEVC · Auto',av1_auto:'AV1 · Auto',high_quality:'High quality','@default':'Windows default'};
function labelFor(id,v){
 if(id==='seconds')return v%60?v+' seconds':v/60+' min';
 if(id==='ram')return Number(v)===0?'No limit':v+' MiB';
 if(id==='priority'&&v==='0')return 'Adaptive';
 if(pretty[v])return pretty[v];
 if(['encoder','container','audio','nvPreset'].includes(id))return v.toUpperCase().replace('_',' · ');
 return v.replace('Mbps',' Mbps');
}
const valueOfSetting=id=>pending[id]??latestAdv[id];
function stage(id,value,refresh=true){
 if(value===latestAdv[id])delete pending[id];else pending[id]=value;
 if(refresh)renderAdvanced();
}
for(const [id,label,opts,group] of advFields){
 const row=document.createElement('label'),text=document.createElement('span');
 row.className='s-row';text.textContent=label;row.appendChild(text);
 const flag=opts.includes('true'),gain=id.endsWith('Gain');
 const sel=document.createElement(flag||gain?'input':'select');
 if(flag){sel.type='checkbox';sel.className='flag';}
 else if(gain){row.className+=' gainRow';sel.type='range';sel.min=0;sel.max=id==='micGain'?300:100;sel.oninput=()=>text.textContent='Volume · '+sel.value+'%';}
 else for(const v of opts.split('|'))sel.add(new Option(labelFor(id,v),v));
 sel.onchange=()=>{
  stage(id,flag?String(sel.checked):sel.value);
  if(page==='audio'&&id.endsWith('Device'))syncMeters(true);
 };
 row.appendChild(sel);byId(group).appendChild(row);adv[id]=sel;rows[id]=row;
}
byId('splitAudio').onchange=()=>{
 stage('sysTrack','1',false);
 stage('micTrack',byId('splitAudio').checked?'2':'1');
};
const profiles={
 performance:['720p','30','5Mbps','8Mbps'],
 balanced:['1080p','30','8Mbps','12Mbps'],
 quality:['1080p','60','15Mbps','20Mbps']
};
byId('preset').onchange=e=>{
 const profile=profiles[e.target.value];if(!profile)return;
 const [size,fps,br,peak]=profile;
 const values={size,fps,br,peak,rate:'VBR',encoder:'h264_auto',depth:'8',bf:'0',gop:'2',speed:'veryfast'};
 for(const [id,v] of Object.entries(values))stage(id,v,false);
 renderAdvanced();
};
function clearPending(){for(const k of Object.keys(pending))delete pending[k];}
function resetKeys(){for(const [k,v] of Object.entries(shortcuts))stage(k,v,false);renderAdvanced();}
byId('resetKeys').onclick=resetKeys;
byId('advReset').onclick=()=>{
 clearPending();
 for(const [id,,list] of advFields)stage(id,list.split('|')[0],false);
 resetKeys();
};
byId('advCancel').onclick=()=>{clearPending();renderAdvanced();if(meterKey)syncMeters(true);};
let submitted={},applying=false;
byId('advApply').onclick=()=>{
 if(applying)return;
 submitted={...pending};
 send({cmd:'apply_advanced',...submitted});
};
function applyResponse(s){
 applying=!!s.applying;
 if(!s.applyDone)return;
 if(s.toast==='Settings saved'){
  for(const [id,v] of Object.entries(submitted))if(pending[id]===v)delete pending[id];
  if(page==='storage')send({cmd:'settings_info',page});
 }
 submitted={};
}
function renderAdvanced(){
 const get=valueOfSetting;
 for(const [id,sel] of Object.entries(adv)){
  const v=get(id);if(v==null)continue;
  if(sel.type==='checkbox')sel.checked=v==='true';
  else if(sel.type==='range'){
   if(!sel.matches(':active')){sel.value=v;rows[id].firstChild.textContent='Volume · '+v+'%';}
  }else if(sel.value!==v){
   if(!Array.from(sel.options).some(o=>o.value===v))sel.add(new Option(labelFor(id,v),v));
   sel.value=v;
  }
 }
 for(const btn of document.querySelectorAll('[data-hk]')){
  if(btn===listeningBtn)continue;
  const key=get(btn.dataset.hk);
  btn.textContent=key&&key!=='none'?key:'Unassigned';
 }
 const split=get('micTrack')!==get('sysTrack');
 byId('splitAudio').checked=split;
 byId('trackRows').hidden=!split;
 const enc=get('encoder')||'auto';
 for(const [id,suffix] of [['speed','qsv'],['nvPreset','nvenc'],['amfPreset','amf']])rows[id].hidden=!enc.endsWith('_'+suffix);
 rows.peak.hidden=get('rate')!=='VBR';rows.audioRate.hidden=get('audio')==='flac';
 const profile=Object.entries(profiles).find(([,v])=>v.every((x,i)=>x===get(['size','fps','br','peak'][i])));
 byId('preset').value=profile?.[0]||'custom';
 const rate=parseFloat(get('br'))||Number(smartRate)||0;
 const perSec=(rate+0.32)*1000000/8388608;
 const seconds=Number(get('seconds')||30),limit=Number(get('ram')||0);
 byId('estimate').textContent=rate?'Estimated buffer · '+Math.ceil(seconds*perSec)+' MiB for '+seconds+'s.'+(limit?' About '+Math.min(seconds,Math.floor(limit/perSec))+'s fit within the limit.':''):'Auto bitrate · estimate available when the encoder reports a rate.';
 summaries.recording.textContent=[labelFor('size',get('size')||'native'),get('fps')==='original'?'Original FPS':(get('fps')||30)+' FPS',labelFor('br',get('br')||'auto')].join(' · ');
 summaries.replay.textContent=labelFor('seconds',String(seconds))+' · '+labelFor('ram',String(limit));
 for(const k of ['videosPath','shotsPath'])byId(k).textContent=get(k)||'';
 const keys=Object.keys(shortcuts).map(get).filter(x=>x&&x!=='none');
 const dirty=Object.keys(pending).length>0;
 const problem=keys.length!==new Set(keys).size?'Choose different shortcuts.':
  get('depth')==='10'&&enc.startsWith('h264')?'H.264 requires Auto or 8-bit.':
  get('container')==='mp4'&&get('audio')!=='aac'?'Select AAC in Audio for MP4.':
  get('rate')==='VBR'&&parseFloat(get('peak'))<parseFloat(get('br'))?'Peak must be at least the target bitrate.':'';
 byId('prefBar').hidden=!dirty;
 byId('advHint').textContent=applying?'Saving…':advBusy?'Stop recording and replay to apply changes.':problem||'Unsaved changes';
 byId('advApply').disabled=applying||advBusy||!!problem||!dirty;
}

let settingsOpen = false;

let galleryOpen = false;
function gallery(on){
 galleryOpen=on;applyViewClasses();drawMedia();
 if(on)send({cmd:'refresh_recordings'});
}
let listeningBtn = null;
let toastTimer = null;
let shotHoldTimer = null;
let shotHoldTick = null;
let shotHoldTriggered = false;
let closeAnimTimer = null;

function setHotkeyCaptureLock(active) {
  send({ cmd: 'set_hotkey_capture', active: !!active });
}

function cancelListeningHotkey() {
  if (!listeningBtn) return;
  listeningBtn.classList.remove('listening');
  if (listeningBtn.dataset.prev !== undefined) listeningBtn.textContent = listeningBtn.dataset.prev;
  listeningBtn = null;
  setHotkeyCaptureLock(false);
}

function applyViewClasses() {
  syncMeters(settingsOpen&&page==="audio");
  document.getElementById('btnSettingsToggle').classList.toggle('on', settingsOpen);
  document.getElementById("viewGallery").className="view "+(galleryOpen?"":"hidden-right");
  const anyOpen = galleryOpen || settingsOpen;
  for(const [id,active] of Object.entries({viewCapture:!anyOpen,viewGallery:galleryOpen,viewSettings:settingsOpen}))
    document.getElementById(id).inert=!active;
  document.getElementById('viewCapture').className = 'view ' + (anyOpen ? 'hidden-left' : '');
  document.getElementById('viewSettings').className = 'view ' + (settingsOpen ? '' : 'hidden-right');


}

function manualMenu(){
 const panel=document.getElementById('manualPanel');
 panel.hidden=!panel.hidden;
 if(!panel.hidden)document.getElementById('gameName').focus();
}
function addReplayGame(){
 const field=document.getElementById('gameName');
 if(field.value.trim())send({cmd:'manual_replay_game',exe:field.value.trim()});
}
function scanRules(open){
 send({cmd:'show_replay_rules',visible:open?'yes':'no'});
}
let rulesKey='';
function renderRules(s){
 if(!s.autoGames)return;
 const key=JSON.stringify([s.autoFullscreen,s.autoGames]);
 if(key===rulesKey)return;
 rulesKey=key;
 const set=(key,value)=>send({cmd:'replay_rule',key,value});
 function toggle(button,key,on){
   button.className='pill-sw'+(on?' on':'');
   button.setAttribute('aria-pressed',String(on));
   button.innerHTML=(on?'ON':'OFF')+'<span class="sw-dot"></span>';
   button.onclick=()=>set(key,on?'off':'on');
 }
 toggle(document.getElementById('autoFull'),'*',s.autoFullscreen);
 const rows=document.getElementById('autoGameRows');
 rows.replaceChildren();
 if(!s.autoGames.length)rows.innerHTML='<div class="hint-note">No saved games. Use Scan or Manual Add.</div>';
 for(const game of s.autoGames){
   const row=document.createElement('div');row.className='s-row';
   const name=document.createElement('div');name.className='s-left';
   name.textContent=game.name.replace(/\.exe$/i,'');name.title=game.name;
   const desc=document.createElement('small');
   desc.textContent=game.rule==='default'?(s.autoFullscreen?'Fullscreen only':'Default'):(game.rule==='on'?'Any game window':'Never');
   name.append(desc);
   const button=document.createElement('button');
   button.setAttribute('aria-label',game.name);
   toggle(button,game.key,game.rule==='on' || (game.rule==='default' && s.autoFullscreen));
   row.append(name);
   if(game.rule!=='default'){
     const reset=document.createElement('button');reset.className='mini-btn';reset.textContent='Reset';
     reset.onclick=()=>set(game.key,'default');row.append(reset);
   }
   const remove=document.createElement('button');remove.className='mini-btn';remove.textContent='Remove';
   remove.onclick=()=>set(game.key,'remove');
   row.append(remove,button);rows.append(row);
 }
}
function toggleSettingsView() {
  closeAllDd();
  if (settingsOpen) cancelListeningHotkey();
  galleryOpen=false; settingsOpen = !settingsOpen;scanRules(false);drawMedia();
  if (settingsOpen) prefPage("");
  applyViewClasses();
}

window.__gfSetOpen = function(open) {
  meterVisible=open;syncMeters(open&&settingsOpen&&page==="audio");
  const drawer = document.getElementById('ovDrawer');
  if (!drawer) return;
  clearTimeout(closeAnimTimer);
  closeAnimTimer = null;
  if (open) {
    if (drawer.classList.contains('anim-closed')) {
      requestAnimationFrame(() => { if(!closeAnimTimer) drawer.classList.remove('anim-closed'); });
    }
  } else {
    closeAllDd();
    cancelListeningHotkey();
    drawer.classList.add('anim-closed');
    closeAnimTimer = setTimeout(() => {
      closeAnimTimer = null;
      send({ cmd: 'overlay_close_done' });
    }, 220);
  }
};

document.getElementById('ovDrawer')?.addEventListener('transitionend', (e) => {
  if (e.target.id === 'ovDrawer' && e.propertyName === 'transform' &&
      e.target.classList.contains('anim-closed')) {
    clearTimeout(closeAnimTimer);
    closeAnimTimer = null;
    send({ cmd: 'overlay_close_done' });
  }
});

function closeAllDd(exceptId) {
  document.querySelectorAll('.c-dd.open').forEach(el => {
    if (el.id !== exceptId) el.classList.remove('open');
  });
}
function toggleDd(id) {
  const el = document.getElementById(id);
  const wasOpen = el.classList.contains('open');
  closeAllDd(id);
  el.classList.toggle('open', !wasOpen);
}
window.addEventListener('click', (e) => {
  if (!e.target.closest('.c-dd')) closeAllDd();
});

function toggleAudio(sec, btn) {
  const next = !btn.classList.contains('on');
  send({ cmd: 'set_setting', section: sec, key: 'enabled', value: next ? 'true' : 'false' });
}

// 1-Second Hold on Screenshot -> Region Snip; quick click -> Full Screenshot
(function wireShotTile() {
  const tile = document.getElementById('ovTileShot');
  const bar = document.getElementById('shotHoldBar');
  let startMs = 0;
  const reset = () => {
    clearTimeout(shotHoldTimer);
    clearInterval(shotHoldTick);
    shotHoldTimer = null;
    shotHoldTick = null;
    bar.style.width = '0%';
  };
  tile.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    reset();
    shotHoldTriggered = false;
    startMs = performance.now();
    shotHoldTick = setInterval(() => {
      const pct = Math.min(100, ((performance.now() - startMs) / 1000) * 100);
      bar.style.width = pct.toFixed(1) + '%';
    }, 33);
    shotHoldTimer = setTimeout(() => {
      shotHoldTriggered = true;
      reset();
      send({ cmd: 'screenshot_region' });
    }, 1000);
  });
  tile.addEventListener('pointerup', () => {
    const wasTriggered = shotHoldTriggered;
    reset();
    if (!wasTriggered) send({ cmd: 'screenshot' });
  });
  tile.addEventListener('pointerleave', reset);
  tile.addEventListener('pointercancel', reset);
})();

// Shortcut key capture
function beginBind(keyName, btn) {
  cancelListeningHotkey();
  listeningBtn = btn;
  btn.dataset.prev = btn.textContent;
  btn.classList.add('listening');
  btn.textContent = 'Press keys...';
  setHotkeyCaptureLock(true);
}

window.addEventListener('blur', () => {
  cancelListeningHotkey();
});

function keyNameFromEvent(e) {
  const k = e.key;
  if (!k || k === 'Control' || k === 'Shift' || k === 'Alt' || k === 'Meta') return null;
  if (/^F\d{1,2}$/i.test(k)) return k.toUpperCase();
  if (k === ' ') return 'SPACE';
  if (k === '-') return 'Minus';
  if (k === '=') return 'Plus';
  if (k.length === 1) return k.toUpperCase();
  const map = { Insert: 'INS', Delete: 'DEL', Home: 'HOME', End: 'END', PageUp: 'PGUP', PageDown: 'PGDN', ArrowUp: 'UP', ArrowDown: 'DOWN', ArrowLeft: 'LEFT', ArrowRight: 'RIGHT' };
  return map[k] || k.toUpperCase();
}

window.addEventListener('keydown', (e) => {
  if (listeningBtn) {
    e.preventDefault();
    e.stopPropagation();
    if (e.key === 'Escape') {
      cancelListeningHotkey();
      return;
    }
    const keyPart = keyNameFromEvent(e);
    if (!keyPart) return;
    const parts = [];
    if (e.ctrlKey) parts.push('CTRL');
    if (e.altKey) parts.push('ALT');
    if (e.shiftKey) parts.push('SHIFT');
    parts.push(keyPart);
    const combo = parts.join('+');
    const keyName = listeningBtn.dataset.hk;
    listeningBtn.classList.remove('listening');
    listeningBtn.textContent = combo;
    listeningBtn = null;
    setHotkeyCaptureLock(false);
    stage(keyName,combo);
    return;
  }
  if (e.key === 'Escape') {
    // Escape peels back one layer at a time: dropdown, then subviews, then the overlay.
    if (document.querySelector('.c-dd.open')) { closeAllDd(); return; }
    if(galleryOpen){gallery(false);return;}


    if (settingsOpen) { prefBack(); return; }
    send({ cmd: 'hide_overlay' });
  }
});

function setCaptureMode(mode) {
  closeAllDd();
  send({ cmd: 'set_capture_mode', mode });
}

let media=[], mediaKey='', thumbs=new Map(), thumbPending=new Set();
const observeThumb=new IntersectionObserver(entries=>entries.forEach(e=>{
 if(!e.isIntersecting)return;
 const c=media[+e.target.dataset.media];
 if(!c || !e.target.isConnected)return;
 if(thumbs.has(c.key))e.target.style.backgroundImage='url('+thumbs.get(c.key)+')';
 else if(!thumbPending.has(c.key)){thumbPending.add(c.key);send({cmd:'thumbnail',name:c.name,dir:c.dir,key:c.key});}
 observeThumb.unobserve(e.target);
}));
window.showThumb=(key,url)=>{
 thumbPending.delete(key); if(!url)return;
 if(thumbs.size>=80)thumbs.delete(thumbs.keys().next().value);
 thumbs.set(key,url);
 document.querySelectorAll('[data-media]').forEach(el=>{if(media[+el.dataset.media]?.key===key)el.style.backgroundImage='url('+url+')';});
};
function renderRecentClips(clips){
 if(!clips)return;
 const key=JSON.stringify(clips);if(key===mediaKey)return;
 mediaKey=key;media=clips;
 const f=document.getElementById('gameFilter'),prev=f.value;
 f.replaceChildren(new Option('All Recordings',''));
 [...new Set(media.map(c=>c.game))].sort().forEach(g=>f.add(new Option(g,g)));
 f.value=prev;if(f.selectedIndex<0)f.selectedIndex=0;
 drawMedia();
}
function drawMedia(){
 observeThumb.disconnect();
 const list=document.getElementById(galleryOpen?'library':'recentList'),filter=document.getElementById('gameFilter').value;
 list.replaceChildren();
 media.forEach((c,i)=>{
  if(galleryOpen?(filter&&filter!==c.game):i>=5)return;
  const item=document.createElement('button');item.className='media';item.title=c.name;
  item.innerHTML='<span class="pic"></span><span style="min-width:0;flex:1"><b></b><small></small></span>';
  const pic=item.firstChild;pic.textContent=c.image?'▧':'▶';pic.dataset.media=i;
  item.querySelector('b').textContent=c.game+' · '+(c.image?'Screenshot':/^replay_/i.test(c.name)?'Clip':'Recording');
  item.querySelector('small').textContent=new Date(c.time).toLocaleString([], {month:'short',day:'numeric',hour:'2-digit',minute:'2-digit'})+' · '+c.size;
  if(c.issue){
    const detail=item.querySelector('small');
    detail.textContent='⚠ '+c.issue;
    detail.style.color='#f5be64';
    item.title=c.name+'\n'+c.issue;
  }
  item.onclick=()=>send({cmd:'play_recording',name:c.name,dir:c.dir});
  item.oncontextmenu=e=>{e.preventDefault();send({cmd:'reveal_recording',name:c.name,dir:c.dir});};
  list.appendChild(item);observeThumb.observe(pic);
 });
 if(!list.childElementCount)list.innerHTML='<div class="empty-note">No captures yet</div>';
}

function renderGamesUi(s) {
  const game = s.captureMode === 'game';
  const busy = !!s.backgroundReplay || s.recordingState !== 0;
  for (const [id,active] of [['btnModeDesktop',!game],['btnModeGame',game]]) {
    const button = document.getElementById(id);
    button.classList.toggle('on',active);
    button.disabled = busy;
    button.setAttribute('aria-selected',String(active));
    button.title = busy ? 'Stop recording and replay to switch modes' :
      id==='btnModeDesktop' ? 'Record the full display' : 'Lock the focused game at start';
  }
  const status=document.getElementById('activeGameBar');
  status.style.display=game?'flex':'none';
  document.getElementById('agDot').className='gc-dot'+(s.targetPid?' hooked':'');
  document.getElementById('agText').textContent=s.targetPid ?
    (busy?'Locked · ':'Ready · ')+(s.targetExe||'Game').replace(/\.exe$/i,'') :
    'Focus a game to start';
}

function showToast(txt) {
  const el = document.getElementById('ovToast');
  document.getElementById('ovToastTxt').textContent = txt;
  el.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.remove('show'), 3200);
}

window.chrome?.webview?.addEventListener('message', (ev) => {
  const s = ev.data;
  if (!s) return;
  if(s.levels){paintLevels(s.levels);return;}
  if(s.info){receiveInfo(s);return;}
  if(s.trayPage){
    closeAllDd();cancelListeningHotkey();galleryOpen=false;
    settingsOpen=s.trayPage==='settings';
    if(settingsOpen)prefPage('');else scanRules(false);
    applyViewClasses();drawMedia();
  }
  if (typeof s.overlayOpen === 'boolean') window.__gfSetOpen(s.overlayOpen);
  if (s.toast) showToast(s.toast);

  renderRules(s);
  if(s.updates)showUpdates(s.updates);
  if(s.advanced){
    latestAdv={...s.advanced,start_stop:s.hkRecord,side_overlay:s.hkSideOverlay,toggle_replay:s.hkToggleReplay,
      save_replay:s.hkSaveReplay,screenshot:s.hkScreenshot,region_screenshot:s.hkRegionShot};
    advBusy=s.recordingState!==0 || !!s.backgroundReplay;
    smartRate=s.smartBitrateMbps;
    applyResponse(s);
    if(settingsOpen)renderAdvanced();
  }
  const bg = !!s.backgroundReplay || !!s.replayEnding;
  const isRec = s.recordingState === 2 && (!bg || s.fileActive);


  const recTile = document.getElementById('ovTileRec');
  recTile.className = 'tile ' + (isRec ? 'rec-live' : 'active');
  document.getElementById('ovRecLbl').innerHTML = isRec ? ('Stop<br/>' + (s.elapsedText || '00:00')) : 'Record';
  recTile.disabled = !!s.replayEnding || !!s.fileClosing || s.recordingState===1 || s.recordingState===3;
  if (s.fileClosing) document.getElementById('ovRecLbl').textContent = 'Saving…';
  else if (bg && s.filePending && !isRec) document.getElementById('ovRecLbl').innerHTML = 'Cancel<br/>start';

  const replay=document.getElementById('ovTileReplay'),save=document.getElementById('saveClip');
  const buffering=bg || (isRec && s.replayEnabled);
  replay.className='tile'+(buffering?' buffer':'');
  replay.disabled=!!(s.replayEnding||isRec||s.filePending||s.fileClosing||s.recordingState===1||s.recordingState===3);
  replay.onclick=()=>send({cmd:bg?'end_background_replay':'instant_replay_action'});
  replay.title=replay.disabled?'Stop recording before switching replay':bg?'Turn off replay':'Start replay';
  document.getElementById('loopState').textContent=buffering&&!s.replayEnding?'ON':'OFF';
  save.disabled=!!(s.replayEnding||!buffering||(bg&&!s.replayReady)||s.fileClosing);
  save.title=save.disabled?'Start replay and wait for the buffer':'Save clip';
  for(const [id,key] of [['recKey',s.hkRecord],['clipKey',s.hkSaveReplay],['shotKey',s.hkScreenshot]])document.getElementById(id).textContent=key||'';

  const readyPill = document.getElementById('ovReadyPill');
  const stateTxt = document.getElementById('ovStateTxt');
  const readiness = (s.recorderStatus || 'initializing').toLowerCase();
  if (s.replayEnding) {
    readyPill.className = 'ready-pill init';
    stateTxt.textContent = 'Stopping replay';
    readyPill.title = 'Releasing the replay buffer';
  } else if (bg && !isRec) {
    readyPill.className = s.fileError ? 'ready-pill err' : 'ready-pill on';
    stateTxt.textContent = s.fileError ? 'File error' : s.fileClosing ? 'Saving' :
      s.filePending ? 'Starting REC' : s.replayReady ? 'Replay on' : 'Buffering';
    readyPill.title = s.fileError ? 'Recording failed. Check storage. Replay remains active.' : 'Background replay';
  } else if (isRec) {
    readyPill.className = 'ready-pill rec';
    stateTxt.textContent = s.elapsedText || '00:00';
    readyPill.title = 'Recording active';
  } else if (readiness === 'ready') {
    readyPill.className = 'ready-pill on';
    stateTxt.textContent = '';
    readyPill.title = s.recorderStatusDetail || 'Recorder ready';
  } else if (readiness === 'error') {
    readyPill.className = 'ready-pill err';
    stateTxt.textContent = 'Error';
    readyPill.title = s.recorderStatusDetail || 'Recorder error';
  } else {
    readyPill.className = 'ready-pill init';
    stateTxt.textContent = 'Setup';
    readyPill.title = s.recorderStatusDetail || 'Initializing recorder...';
  }

  const setSw = (id, txtId, on) => {
    document.getElementById(id).classList.toggle('on', !!on);
    document.getElementById(txtId).textContent = on ? 'ON' : 'OFF';
  };
  setSw('ovSys', 'ovSysTxt', s.systemAudio);
  setSw('ovMic', 'ovMicTxt', s.micAudio);

  document.getElementById('ovHotkeyPill').textContent = (s.hkSideOverlay || 'ALT+Z').replace(/\+/g, ' + ');
  document.getElementById('ovFootKeys').textContent =
    (s.hkRecord || 'F9') + ' Rec · ' + (s.hkSaveReplay || 'Alt+F10') + ' Clip · ' + (s.hkScreenshot || 'Ctrl+0') + ' Shot';

  renderRecentClips(s.recentClips);
  renderGamesUi(s);
});
applyViewClasses();
send({ cmd: 'ready' });
</script>
</body>
</html>)HTML";
    return detail::Utf8ToWideHtml(std::move(html));
}

}
