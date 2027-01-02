# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Repository Layout

One or more build directories sit **next to** `itksnap/` (not inside it). Their names reflect the platform/config, e.g. `xc64dbg`, `xc64rel`, `vc22`, `vce64dbg`. All source lives under `itksnap/`. Builds are always out-of-source.

## Build Commands

Build from an existing configured build directory (replace `<build>` with the actual directory):

```sh
# Single-config generators (Ninja, Unix Makefiles)
cmake --build <build> --parallel

# Multi-config generators (Visual Studio) — specify --config
cmake --build <build> --config Debug --parallel
cmake --build <build> --config Release --parallel

# Build a specific target
cmake --build <build> --target ITK-SNAP --parallel
cmake --build <build> --target itksnap-wt --parallel
```

Configure a new build from scratch (requires ITK ≥ 5.4, VTK ≥ 9.3.1, Qt6):
```sh
cmake -G <generator> <path-to-itksnap-source> \
  -DITK_DIR=<itk-build> -DVTK_DIR=<vtk-build> \
  -DQt6_DIR=<qt6-prefix>/lib/cmake/Qt6
```

After cloning, submodules must be initialized:
```sh
git submodule init && git submodule update
```

### Building without Qt

The desktop application always has every module. With `-DSNAP_BUILD_QT_GUI=OFF`, only the Logic and Model libraries (`itksnaplogic`, `itksnapui_model`) and their tests are built, without looking for Qt, and modules can be left out. This is meant for ITK-SNAP in the browser (WebAssembly).

| Option | When OFF |
|--------|----------|
| `SNAP_WITH_SSH` | no `scp://` and `sftp://` images or SSH tunnels; libssh not needed |
| `SNAP_WITH_REMOTE_IO` | no `http(s)://` and `fw://` images or REST client; libcurl not needed. Must be ON for DLS and DSS |
| `SNAP_WITH_DLS` | no deep learning server; the AI tools have no models |
| `SNAP_WITH_DSS` | no distributed segmentation and no `itksnap-wt` |
| `SNAP_WITH_IPC` | no synchronization between ITK-SNAP windows |
| `SNAP_BUILD_TESTING` | no tests |

- The code checks `SNAPFeatures.h` with `#if SNAP_WITH_...`. Do this in as few `.cxx` files as possible, and never in a header: the layout of a class must not depend on the options.
- A model that is left out is null in `GlobalUIModel`. The Qt code can rely on all of them; code in `GUI/Model` and `GUI/Renderer` can't. The tools ask `GlobalUIModel` (e.g., `GetDLSModelIds()`), which answers either way.
- After changing Logic or Model code that uses one of these modules, check that it still builds with all of them OFF. The CI only builds the desktop application.
- Another project can use ITK-SNAP with `add_subdirectory()` and link to `itksnapui_model` and `itksnaplogic`. Then `SNAP_BUILD_QT_GUI` and `SNAP_BUILD_TESTING` default to OFF (the Qt GUI can't be built this way), and nothing is packaged. The command-line tools of c3d and greedy are only built with the Qt GUI.

## Running Tests

Tests use CTest (CDash dashboard: `my.cdash.org`, project `ITK-SNAP`):

```sh
cd <build>
ctest                          # run all tests (single-config)
ctest -C Debug                 # run all tests (multi-config)
ctest -R IRISApplicationTest   # run a specific test by name
ctest -R testRLE               # run a specific test
ctest --output-on-failure      # show output for failing tests

# GUI tests need a display on Linux:
xvfb-run -a ctest -R Workspace
```

GUI tests are launched as `ITK-SNAP --test <TestID> --testdir <TestData>` and have a 180-second timeout. Set `SNAP_GUI_TEST_ACCEL` lower than `1.0` on slow machines.

## Architecture: Three-Tier MVP with ITK Events

The codebase follows a strict three-tier architecture. Dependencies only flow downward.

### Tier 1 — Logic (`Logic/`)

Pure image processing, no GUI dependency. All classes inherit from `itk::Object` and use `itk::SmartPointer<T>` (aliased as `SmartPtr<T>`). The central class is `IRISApplication` (`Logic/Framework/IRISApplication.h`), which owns image data, manages undo/redo, and coordinates all application operations.

When state changes, logic classes fire typed `itk::EventObject` subclasses defined in `Common/SNAPEvents.h`.

### Tier 2 — UI Model (`GUI/Model/`)

Toolkit-independent presenter layer. All models inherit from `AbstractModel` (`Common/AbstractModel.h`), which itself inherits `itk::Object`. Models subscribe to Logic events via `Rebroadcast(src, srcEvent, trgEvent)` and translate them into UI-relevant state.

Values exposed to the View are wrapped in `PropertyModel<T>` or `AbstractRangedPropertyModel<T>` (for sliders with min/max/step). These fire a `ModelUpdateEvent` when their value or domain changes. The top-level model is `GlobalUIModel` (`GUI/Model/GlobalUIModel.h`), instantiated once in `main.cxx`.

An `EventBucket` collects all fired events between `Update()` calls so models process a batch at once.

### Tier 3 — Qt View (`GUI/Qt/`)

Qt widgets and windows. The `GUI/Qt/Coupling/` system provides `AbstractWidgetDataMapping` that binds a Qt widget to a `PropertyModel` bidirectionally:
- Model change → `UpdateWidgetFromModel(EventBucket)`
- User interaction → `UpdateModelFromWidget()`

Typical usage is a one-liner: `makeCoupling(ui->mySpinBox, myModel)`.

## Key Subsystems

**Image Layers** (`Logic/ImageWrapper/`): `ImageWrapper<TImage>` wraps an ITK image with display, slicing, and IO. Specialized as `ScalarImageWrapper`, `VectorImageWrapper`, `LabelImageWrapper`. Iterate over layers with `LayerIterator` by role (`MAIN_ROLE`, `OVERLAY_ROLE`, `LABEL_ROLE`).

**RLE Label Images** (`Logic/RLEImage/`): Custom ITK-compatible image type using run-length encoding for memory-efficient storage of segmentation label images. Fully interoperable with ITK iterators.

**Slice Rendering** (`GUI/Renderer/`): `AbstractVTKRenderer` / `AbstractVTKSceneRenderer` decouple VTK pipelines from Qt widgets. 2D slices use a custom OpenGL2 renderer (new in 4.4): `SliceViewRenderer` draws one slice view, the layers and then the overlays (crosshairs, polygons, the active tool, ...), and doesn't depend on Qt; 3D view uses VTK.

**Interaction Modes**: What the mouse and the keys do in a slice view is in `GUI/Model`, so that the web version can share it. The modes (`CrosshairsInteractionModel` for crosshairs and zoom/pan, `ThumbnailInteractionModel`, `SnakeROIModel`, `InteractiveRegistrationModel`, `PaintbrushModel`, `PolygonDrawingModel`, `AnnotationModel`) inherit from `SliceInteractionModel`, and `SliceInteractionCoordinator` holds them, one coordinator per view. The coordinator passes each event to the thumbnails, the active tool, then the crosshairs, until one of them uses it. In Qt, `SliceInteractionEventFilter` converts events for it. `SliceViewPanel` shows the mouse cursors and warnings that the models ask for, and the context menus.

**Questions to the user** (`GUI/Model/UserRequestQueue.h`): a command in `GUI/Model` that has to ask something is a coroutine (`Task<>`, given to `UserRequestQueue::Run()`), and waits with `co_await queue->Ask(...)`. `UserRequest.h` lists the questions, with the facts and the type of the answer but no text. The wording, buttons and layout are in the view: `QtUserRequestHost` has one `Ask()` per question. Each question names the parts of the UI state that it depends on (`UIStateSnapshot`), and gets no answer if one of them changed.
- Only use coroutines in commands that wait for the user, not in Logic or in property models. Long computations still need a thread, and SSH passwords stay blocking.
- Take parameters by value. After each `co_await`, look up layers again by id. Don't hold a wait cursor or a lock across one.

**Workspace / Remote** (`Logic/WorkspaceAPI/`): Workspace file format, REST client, and SSH tunneling for the distributed deep learning segmentation (DLS) framework.

**Submodules** (`Submodules/`):
- `c3d` → image algebra library (`cnd_api`, `cnd_driver`) and `c3d` CLI
- `greedy` → deformable image registration library (`greedyapi`) and `greedy` CLI
- `digestible` → T-Digest approximate quantile statistics

## Executables

| Target | Entry Point | Description |
|--------|-------------|-------------|
| `ITK-SNAP` | `GUI/Qt/main.cxx` | Main GUI application |
| `itksnap-wt` | `Utilities/Workspace/WorkspaceTool.cxx` | CLI workspace manipulation |

CLI flags for the GUI: `-g` (main image), `-s` (segmentation), `-o` (overlays), `-w` (workspace), `--test TESTID` (automated test), `--lang`, `--threads`, `--scale`.

`--url URL` is the flag used by the Windows URL-scheme registry handler (`shell/open/command`). It triggers single-instance forwarding: image URLs are sent to the first already-running ITK-SNAP instance via IPC and the new process exits immediately; workspace URLs (`.itksnap`) always open a new window. The NSIS installer registers all `itksnap-*` schemes with `ITK-SNAP.exe --url "%1"`.

## Registering New Tests

Tests are not in `CMakeLists.txt`. It includes `Testing/SnapTesting.cmake` (options, test data paths), which includes four files next to it in `Testing/`:

- **`UnitTests.cmake`** — tests of logic and models that do not run ITK-SNAP itself. They must build without Qt.
- **`QtTests.cmake`** — tests of pieces of the Qt GUI that do not run ITK-SNAP itself, and programs that are run by hand. Only used when `SNAP_BUILD_QT_GUI` is ON, like `GUITests.cmake`.
- **`RemoteTests.cmake`** — images and workspaces at remote URLs, including the tests against `remote_test_server.py`.
- **`GUITests.cmake`** — the `GUI_TESTS` list and `ADD_SNAP_GUI_TEST` (ITK-SNAP run with a test script), and the `itksnap-wt` tests.

These files are included, not added as subdirectories, so paths in them are relative to the top of the source tree. Anything that must apply to every test (e.g., the Windows `PATH` block) goes at the end of `SnapTesting.cmake`.

**Do not add an executable per test**: with static libraries each one takes a lot of disk space (#353). Unit tests are built into `itksnap_logic_tests` (logic library only, no Qt), `itksnap_model_tests` (UI models) and `itksnap_qt_tests` (Qt), and run as `itksnap_logic_tests <test> [args]`. To add one:

1. Write `MyTest.cxx` with `int MyTest(int argc, char *argv[])` instead of `main()`. The function has the name of the file. Arguments start at `argv[1]`, and `argv[0]` is the path of the executable.
2. Put everything else in the file in an anonymous namespace. Many tests define classes with the same name (e.g., `SimpleSystemInfoDelegate`), and the linker silently mixes them up otherwise.
3. Add the file to `TESTS` of the `SNAP_ADD_TEST_DRIVER` call, and an `add_test` with `COMMAND itksnap_logic_tests MyTest ...`.

## CMakeLists.txt: Registering New Headers

Whenever a new header file is added to the source tree it must also be added to `CMakeLists.txt` so that QtCreator's file browser and search index include it. There are three lists:

- **`LOGIC_HEADERS`** (around line 320) — headers under `Common/`, `Logic/`, and any toolkit-independent code.
- **`UI_MOC_HEADERS`** (around line 800) — Qt widget/model headers that contain `Q_OBJECT` or `Q_GADGET` and must be processed by `moc`.
- **`UI_NONMOC_HEADERS`** (around line 885) — Qt-related headers that do *not* need `moc` (pure interfaces, coupling helpers, delegates without signals).

Within each list, entries are sorted alphabetically by path. The `.cxx` source files are registered in separate `SET(...)` blocks (`SNAP_CXX`, `UI_QT_CXX`, etc.) that are already nearby in the file.

## DLS Threading

The Deep Learning Segmentation (DLS) subsystem (`GUI/Model/DeepLearningSegmentationModel.{h,cxx}`, `GUI/Qt/Windows/DeepLearningServerPanel.cxx`) checks the server status on a `QtConcurrent` worker thread every 10 s. Everything else (interactions, pipeline lists) runs on the GUI thread. The rules:

- **The worker uses only a snapshot.** `GetStatusCheckRequest()` runs on the GUI thread and captures the server hash, the actual URL (local port, SSH proxy or remote) and whether the SSH tunnel is missing. `AsyncCheckStatus(request)` uses only that request, `m_RESTSharedData` and `m_Mutex`. It never reads `m_ServerIndex`, `m_ServerProperties`, `m_LocalPortNumber` or the proxy URL.
- **Results are applied on the GUI thread.** `ApplyStatusCheckResponse` drops a result whose hash no longer matches the selected server. The model list is fetched inside the status check, so `GetRemotePipelines()` returns cached data and never touches the network or the mutex.
- **One check at a time.** The panel keeps a single `m_StatusCheckWatcher`. A check requested while one is running sets `m_StatusCheckPending` and runs as soon as the first finishes.
- **The panel outlives its check.** The worker lambda captures the model and the request, not the panel. The panel destructor waits for a check still running, because the model is deleted soon after the panel at application exit. That wait is bounded by the 10 s connection timeout.
- `m_Mutex` only serializes REST I/O. Interactions run on the GUI thread while holding it, and `processEvents()` in the progress dialog can re-enter them; `DLSInteractionModel::Interact()` guards against that by ignoring a prompt made while another is running.

## AI Brush Objects (#217)

The AI brush and AI lasso (the paintbrush and polygon tools in AI mode) turn each click, scribble or lasso into a `DLSInteractionModel::Interaction` and hand it to an interaction model. `GlobalUIModel::GetDLSInteractionModel(model_id)` picks the model, and `GetActiveDLSInteractionModel()` works out the active one from the toolbar mode and the tool settings.

- `DLSInteractionModel` (`GUI/Model/`) is the base: `Interact()` ignores re-entrant calls and shows the drawing in progress while the server works.
- `DLSObjectInteractionModel` is for 3D models that can restore their state (`restore_state` in `/v3/models`). The brush works on one object at a time: a prompt adds to the selected object or starts a new one, and asks through the `UserRequestQueue` (`AddOrNewObjectRequest`, a popup in Qt) when it can't tell. `Interact()` then returns `WAITING`, and goes on when there is an answer, unless the selection, label or segmentation changed. Each result only changes its own object.
- `DLSSimpleInteractionModel` is for the other models (2D models like SAM2): each result replaces the voxels of the active label, as the AI brush always did, and the server starts over when the active label changes.
- `AbstractDLSBackend` (`DeepLearningSegmentationModel`) only talks to the server: `Prepare()` (session and image), `Interact()`, `Reset()`, `RestoreState()`. It never touches the segmentation. A 2D model's mask comes back as voxels of the slice, with the slice as the mask's image region.

**Objects.** A `DLSObject` is a history of steps. Its voxels are those with its id in the layer's object id image and its label. `LabelImageWrapper::GetObjectIdImage()` is an `RLEImage<unsigned int>` made on the first step (`GetOrCreateObjectIdImage`), so there is no cost when the AI brush isn't used. Object ids are never saved, and the objects are forgotten when the segmentation layer, its image or the time point changes. Their ids are dropped with them (`ForgetObjects`), so the old voxels select as plain regions, and the undo points of forgotten objects only change the labels (the payload checks `GetObjectGeneration()`). A voxel only belongs to an object if it has the id of an object of its own label, so voxels painted over an object with another label select as a region too. Each step covers the voxels it adds and remembers what was under them, and voxels the result leaves out are uncovered; the class comment of `DLSObject` explains the data structures.

**Undo.** Each step stores one undo point. Its label delta is the usual one, and its `UndoCommitPayload` (`DLSObjectPayload`) holds the object id delta and the selection before and after, which `OnUndo()`/`OnRedo()` put back. A step that changes no labels still gets an undo point, since the server's state moved on, named "... (no change)".

**Server state.** The server only knows the object being worked on. `AbstractDLSBackend::GetStateGeneration()` changes whenever the server's state changes or may have been lost (a new session or image, or any prompt, reset or restore). Before each prompt, `DLSObjectInteractionModel::SyncServer()` checks the object, its step and the generation against what the server was last given. If they differ, it sends `RestoreState()`: the mask after the step and the prompts that led to it, so the next prediction is exactly what it would have been. If the server ended the session (404 "Invalid session", `SessionLostException`), a new one is started, the state restored, and the prompt sent once more.

**Wire format** (itksnap-dls v3 API; the status check requires `api_versions` to contain 3). Masks in both directions are gzipped little-endian `uint32`: the bounding box `x0, y0, z0, sx, sy, sz`, then for each row of the box (x fastest) the lengths of runs that alternate off and on, starting with off (which may be 0) and summing to `sx`. An empty mask is a zero box with no runs, and a 2D mask has `z0 = 0, sz = 1`. They are written straight from the runs of a `DLSMask` (`EncodeMaskRuns` and `DecodeMaskRuns` in `DeepLearningSegmentationModel.cxx`). Errors come back as HTTP status codes with `{"detail": ...}`.

**Model cards.** `/v3/models` lists each model with an optional `"info"` object (`name`, `version`, `url`, `citation`, `license`; itksnap-dls 0.1.8, the minimum version). `ParseRemotePipelines` reads it into `RemoteModelMetadata`, and the `ModelCard...` property models of `DeepLearningSegmentationModel` expose the card of one model to the "Interactive Models" tab of `DeepLearningServerPanel`. That choice is only for looking: the model a tool uses is chosen in the tool's panel, whose "about" button opens the tab on that model (`PreferencesDialog::ShowDeepLearningModelCard`).

**Masks.** `DLSMask` is a run-length encoded set of voxels in the segmentation's index space. Masks are never made into full images except in the tests.

**Nothing changes under an interaction.** The add-or-new popup is modal and the server wait processes events, so 4D replay is only allowed in the crosshairs and zoom/pan modes (`GlobalState::Is4DReplayAllowed`), and an image sent by another ITK-SNAP waits while a modal dialog is open or an interaction is running (`MainImageWindow::onIPCDrop`).

**Tests:** `DLSObjectInteractionModelTest` (with a fake server), `TestUndoPayloadAndObjectIds`, `ReplayModesTest`, and `DLSServerBackendTest`, which talks to a real server and is skipped unless `ITKSNAP_DLS_TEST_URL` is set (e.g., `localhost:8911`).

## Common Patterns

- Use `SmartPtr<T>` (= `itk::SmartPointer<T>`) and `irisNew<T>(...)` for logic objects; raw `new` only for Qt-owned widgets.
- `irisITKObjectMacro(ClassName, SuperClass)` declares the class boilerplate (New, Self, Superclass typedefs).
- `Registry` (`Common/Registry.h`) is used for all INI-style settings files (`.itksnap` workspace format).
- The `PropertyModel` pattern is the correct way to expose any settable value from a UI model to a widget — do not bypass it with direct getter/setter calls into logic.
- Vector math uses `vnl_vector_fixed`-based types defined in `Common/IRISVectorTypes.h` (`Vector3d`, `Vector3ui`, etc.).
- **ITK→Qt event routing**: always connect ITK events to `onModelUpdate(EventBucket)` (via `LatentITKEventNotifier::connect`), then dispatch inside `onModelUpdate` using `b.HasEvent(SomeEvent(), source)`. Never connect to a dedicated slot that ignores the bucket — the bucket coalesces batched events and prevents duplicate handling.
