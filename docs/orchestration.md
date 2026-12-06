# Omakord Orchestration (`t3-pipeline` L2)

- **Pipeline level:** L2 · Full Pipeline
- **Source of truth:** `openspec/project.md` and `openspec/changes/<milestone>/`
- **Model routing (cross-family):**
  - **Orchestrator:** Gemini 4 Neon (main thread) — contract, worktree split, hot-file queue, merge on `🟢` SHA, cleanup, Wit logging.
  - **Executors:** OpenAI Codex (`codex`) or Antigravity full pool (`claude-sonnet-5-5` / `gemini-4-neon`) for complex modules; **Light Mode (`H`)** `antigravity` (`gemini-4-hydrogen`) for well-specified boilerplate, tests, scripts, and isolated modules.
  - **Reviewers:** Always opposite model family from Executor (`claude-opus-5-5` on `antigravity_3`/`antigravity_2`/`antigravity_4` when Codex/Gemini wrote; `codex` when Claude/Gemini wrote).
  - **Fixer cap:** Maximum 2 rounds per PR; trivial nits fixed directly by Orchestrator.
- **Hot files (serialized):** `omakord.pro`, `src/main.cpp`, `src/backend.h`, `src/backend.cpp`, `src/Main.qml`, `src/resources.qrc`.
- **Parallelizable directories:** `worker/` is completely decoupled from `src/`.
