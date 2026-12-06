# Omakord

Open-source Linux/Omarchy desktop app — альтернатива OrbKord на открытых AI-моделях (audio-to-MIDI, live chord detection, harmoniser, notation) с современным UX/UI в стиле приложений Omarchy.

## Обязательные скиллы и пайплайн

- **`t3-pipeline`** (`~/.agents/skills/t3-pipeline/SKILL.md`) — основной пайплайн разработки (уровни L0/L1/L2, кросс-семейная оркестрация Gemini + Codex + Opus 5.5, worktree, ревью, OpenSpec).
- **`omarchy-app`** (`~/.agents/skills/omarchy-app/SKILL.md`) — стандарты UX/UI, темизации (`colors.toml`), Wayland/Hyprland интеграции и упаковки приложений Omarchy.
- **`grill-me`** (`~/.agents/skills/grill-me/SKILL.md`) — старт проектирования через структурированное интервью до написания кода.

## Окружение ноутбука

- OS: Omarchy (Arch Linux, Hyprland/Wayland, PipeWire).
- Смежные инструменты на машине: REAPER, MuseScore 4, Node 26, Python 3.12+ (`uv`), Rust/Cargo.
- Железо: ASUS ZenBook UX363EA (интегрированная графика Intel — учитывать производительность локального инференса ONNX/GGUF/CPU/Vulkan!).

## Правила

- Не начинать кодить, пока не завершено интервью `grill-me` и не согласованы MVP, стек и архитектура.
- Секреты никогда не хранить в репозитории, `AGENTS.md` или Wit.
- Знания и итоги значимых этапов фиксировать в Wit (`~/Wit`, skill `wit`).
