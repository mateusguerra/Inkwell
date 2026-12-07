# Writerdeck Phase 4 — Repository Assessment

## Existing architecture

Inkwell runs an Alpine ARMv7 userspace in a chroot over the Kindle's stock bootloader and kernel. `src/linux/boot.sh` mounts `alpine.img`, switches USB to networking, starts the Wi-Fi driver and preserves a one-shot recovery path to the Kindle UI. `own-init` launches the C home process and background services. Each app is a separate native process.

The UI is a custom C framebuffer toolkit: `eink.h` handles the framebuffer, Lab126 refresh ioctls, touch and power input; `gfx.h` and `ui.h` provide drawing primitives and controls. The PW3/PW4 differences are isolated in `board.h`. These low-level components are a strong foundation and should remain.

## Existing features

- `books.c` and `render.js` keep one MuPDF process open while reading EPUB, PDF, TXT, MOBI, FB2, XPS, CBZ and CBT. They provide page navigation, font sizing, PDF columns, comic panels, bookmarks and saved page position.
- `home.c` shows the clock, battery, frontlight slider and a draggable grid loaded from `/etc/own/apps`.
- `notes.c` provides text notes with an on-screen keyboard and periodic autosave. Settings, Wi-Fi, SSH, Bluetooth, browser, dashboard, sketch and notes apps are separate programs.
- `sleep.h` draws a night scene or the Dashboard image, dims the frontlight, suspends, and redraws the app after wake.
- Bluetooth service and UI code exist, but hardware keyboard input is not wired into the shared UI event loop. Current PW4 Bluetooth operation is unverified.

## Limitations and likely performance costs

- The home screen has no reading state, and the launcher includes game and AI entries that are outside Writerdeck's product scope.
- The Books library recursively scans `/mnt/us/documents` to depth two (up to 400 files) every time the list is opened. It stats each entry and opens a separate progress file for each book. It has no persistent catalog, covers, search, collections, or incremental change tracking.
- Book metadata is read from MuPDF only when opening a book. EPUB reflow calls `doc.layout()` and `countPages()` before drawing the first page, so pagination can delay first display. MuPDF is a persistent helper only for the lifetime of the Books process; rendered pages and metadata are not cached across launches.
- Progress and bookmarks are stored per path under `/mnt/us/linux/reader`. This is useful existing state, but it does not detect a replaced file at the same path or provide a shared library record.
- Manga is limited to CBZ/CBT and the existing panel heuristic; CBR, volume metadata, cover discovery and page-position indexing are absent.
- Notes are plain text. The sleep screen has no cover, custom image, clock or user-selected text modes. The new Files screen only browses directories and opens supported documents; rename/delete/import management and a benchmark suite are still absent.
- `README.md` describes a Terminal app that is not present in the current app registry. `WRITERDECK_IMPLEMENTATION.md` mainly describes earlier Bluetooth and keyboard work and is not a current Phase 4 plan.

Actual Kindle timing and memory baselines are not available from this development host. Reader performance benchmarks must distinguish local/fixture results from PW4 measurements.

## Reference review

KOReader keeps document settings and reading state in sidecar metadata rather than rewriting the book; its default sidecar directory is `<book>.sdr`. It also maintains a separate book-information/cover cache. These are useful patterns for keeping imports cheap and cache invalidation explicit. KOReader's EPUB rolling reader can rerender only the current chapter for some adjustments, but documents that this partial path can leave features such as TOC and statistics incomplete, so Writerdeck should only consider a similar tradeoff after measuring MuPDF's current layout cost. See [KOReader DocSettings](https://github.com/koreader/koreader/blob/master/frontend/docsettings.lua), [cover-browser book info cache](https://github.com/koreader/koreader/blob/master/plugins/coverbrowser.koplugin/bookinfomanager.lua), and [reader rolling partial rendering](https://github.com/koreader/koreader/blob/master/frontend/apps/reader/modules/readerrolling.lua).

## Proposed architecture and migration

1. **Reading-first shell:** Replace the app grid with a home view centered on resume, recent reading and five stable destinations: Reading, Library, Writing, Files and Settings. Keep Wi-Fi, Bluetooth and SSH reachable under Settings. Preserve all existing app code until its replacement is available.
2. **Shared catalog:** Add one small persistent catalog keyed by normalized path plus file size and modification time. Register discovered files first; show them immediately. Extract lightweight metadata and covers lazily, then process chapter/TOC data as background work. Keep reading position, bookmarks and collection membership in the shared record or a documented sidecar. Avoid content hashing on every launch.
3. **Reader performance:** Keep MuPDF as the initial renderer. Instrument discovery, catalog lookup, metadata extraction, document open, layout, first render, resume, and page turn separately. Cache stable metadata/covers first; only change pagination or rendering after the measurements identify a bottleneck.
4. **Manga:** Extend the catalog with a manga type and series/volume fields. List ZIP entries without decoding images, render one page on demand, cache only a small bounded set, and add RTL/LTR page progression. Investigate CBR separately before adding a dependency.
5. **Writing and files:** Reuse the current text buffer and autosave code for a Markdown/plain-text workspace. Add file browsing and safe import/rename/delete actions over `/mnt/us`, with document reading launched through the existing Books reader.
6. **Sleep screen:** Preserve the existing suspend path. Add cached cover/custom-image rendering and settings as a separate layer; do not generate or decode images during each sleep transition. Validate the real PW4 wake/suspend cycle before claiming hardware compatibility.
7. **Scope and release:** Exclude Quill, TriKing and other out-of-scope apps from the Writerdeck image while retaining their source until the transition is stable. Keep recovery and stock-UI handoff intact. Document and benchmark each milestone.

## Milestones

- **P0 — Foundation:** Design tokens/components, reading-first home, five-section navigation, empty states, catalog schema and benchmark baseline harness.
- **P1 — Books:** Shared catalog, progressive registration/metadata, EPUB reader opening and resume measurements, progress and bookmark migration.
- **P2 — Indexing:** Incremental scans, metadata/cover cache, background processing and large-library benchmarks.
- **P3 — Manga:** CBZ/CBR investigation, series/volume organization, bounded image cache and page progress.
- **P4 — Sleep:** Cover/custom image, clock and text modes with preview/settings and hardware sleep validation.
- **P5 — Writing/files:** Markdown and plain-text workspace, quick notes, journal and file management.
- **P6 — Refinement:** Keyboard event pipeline, performance/battery tuning, docs and device compatibility results.

## Implementation checkpoint

**P0a — Reading-first shell (implemented):** `home.c` now shows the latest saved reading position, recent items, frontlight and five destination buttons. It reads the existing reader state files, so it does not scan or paginate books on startup. A basic userstore file browser opens supported books through the existing reader. Settings now links to Wi-Fi, Bluetooth and SSH. The image build no longer compiles/packages Quill or TriKing.

**P0b — Catalog and reader timing (implemented, hardware measurements pending):** Books now maintains `/mnt/us/linux/library/catalog.tsv`, indexed by path, byte size and modification time. A matching entry reuses the saved title/progress summary without reopening that book's state file; mismatches are refreshed from the existing per-book reader state. Those sidecars remain authoritative for page position and bookmarks. The index is bounded at 400 entries, matching the current library limit. The reader appends helper timings for document open plus initial EPUB layout, relayout, page rendering, bounds, outline and library discovery to `/mnt/us/linux/reader-bench.tsv`; rows include timestamp, elapsed milliseconds, file size and path. These are instrumentation points, not PW4 benchmark results.

**EPUB failure diagnostics (implemented, target validation pending):** Books writes durable stage markers to `/mnt/us/linux/reader.log`, and MuPDF stderr to `/mnt/us/linux/mutool.log`, so failures can be collected over USB. Open/layout waits are capped at five minutes. The disposable MuPDF process is given a higher OOM score so it is preferred over the UI if the kernel must reclaim memory. This improves crash containment; it does not yet reduce EPUB layout's peak memory use.

**Still pending:** This catalog does not yet move directory walking or metadata extraction to background work, cache covers, support collections/search, or remove the 400-book cap. It currently verifies cached paths while scanning, so the scan still stats the document tree; measurements must establish whether avoiding per-book sidecar opens helps on target hardware. The benchmark log records individual reader stages but does not yet provide controlled cold/warm fixture runs, CPU/RSS sampling or an analysis command. File rename/delete, Markdown editor and PW4 visual validation are also pending. No timing claims are made yet.
