// Test: the parent class of the models that handle the mouse in a slice view.
//
// This test sends pointer events to a mode that writes down what it gets, on
// a display with two pixels per logical pixel, and checks that:
//
//   - a click lands on the voxel that is drawn there, also when the view is
//     tiled, where a drag stays in the cell where it began
//   - the layer under the pointer and the thumbnails are told apart
//   - a mode is dragging from a press that it used until the release
//   - a double click is another press, but does not start a drag
//   - Option+click, and the drag after it, go to the next mode if asked
//   - Ctrl+click and Shift+Ctrl+click pick labels, but not outside of the image
//   - a new mouse cursor is only announced when it changes
//
// It also checks that the coordinator of a slice view passes events to the
// thumbnails, the mode of the selected tool and the crosshairs, in that order,
// until one of them uses the event.

#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "GenericSliceModel.h"
#include "DisplayLayoutModel.h"
#include "GlobalState.h"
#include "LabelPickingModel.h"
#include "SliceInteractionCoordinator.h"
#include "SliceInteractionModel.h"
#include "SliceWindowCoordinator.h"
#include "SNAPEvents.h"
#include "UIReporterDelegates.h"
#include "ImageIODelegates.h"
#include "IRISException.h"
#include "SystemInterface.h"
#include "ColorMap.h"
#include "itkCommand.h"
#include "itksys/SystemTools.hxx"
#include <iostream>

typedef SlicePointerEvent Ev;

class DummySystemInfoDelegate : public SystemInfoDelegate
{
public:
  DummySystemInfoDelegate(const char *argv0, std::string dataDir)
    : m_ExecutableName(argv0), m_DataDir(dataDir) {}

  std::string GetApplicationDirectory() override
  { return itksys::SystemTools::GetFilenamePath(m_ExecutableName); }

  std::string GetApplicationFile() override { return m_ExecutableName; }
  std::string GetApplicationPermanentDataLocation() override { return m_DataDir; }
  std::string GetUserDocumentsLocation() override { return m_DataDir; }
  std::string GetTempDirectory() override { return m_DataDir; }
  std::string EncodeServerURL(const std::string &url) override { return url; }

  void LoadResourceAsImage2D(std::string, GrayscaleImage *) override {}
  void LoadResourceAsRegistry(std::string, Registry &) override {}
  void WriteRGBAImage2D(std::string, RGBAImageType *) override {}

protected:
  std::string m_ExecutableName, m_DataDir;
};

class DummyColorMapPresetNameSource : public AbstractColorMapPresetNameSource
{
public:
  std::string GetPresetName(ColorMap::SystemPreset preset, bool) override
  { return "Color Map " + std::to_string(static_cast<int>(preset)); }
};

// A viewport of 600 x 400 pixels, which is 300 x 200 logical pixels
class DummyViewportReporter : public ViewportSizeReporter
{
public:
  irisITKObjectMacro(DummyViewportReporter, ViewportSizeReporter)

  bool CanReportSize() override { return true; }
  Vector2ui GetViewportSize() override { return Vector2ui(600, 400); }
  float GetViewportPixelRatio() override { return 2.0f; }
  Vector2ui GetLogicalViewportSize() override { return Vector2ui(300, 200); }

protected:
  DummyViewportReporter() {}
};

static int n_failures = 0;

static void check(bool condition, const std::string &what)
{
  std::cout << (condition ? "  ok    " : "  FAIL  ") << what << std::endl;
  if (!condition)
    n_failures++;
}

// A mode that uses left clicks (or clicks with another button) over an image,
// and writes down what it gets
class RecordingMode : public SliceInteractionModel
{
public:
  irisITKObjectMacro(RecordingMode, SliceInteractionModel)

  std::string log;
  Ev::Button  button = Ev::LEFT;
  Vector3d    x_slice, x_press;
  bool        thumb = false, full = false, dragging = false, hovering = false;
  double      moved = 0.0;
  ImageWrapperBase *layer = nullptr;

  void SetPass(bool pass) { m_PassCursorClicks = pass; }
  using SliceInteractionModel::SetMouseCursor;
  using SliceInteractionModel::Warn;

protected:
  void Record(const char *what, const Ev &ev)
  {
    log += what;
    x_slice = m_XSlice;
    x_press = m_LastPressXSlice;
    layer = m_HoverLayer;
    thumb = this->IsOverThumbnail();
    full = this->IsOverFullLayer();
    dragging = this->IsDragging();
    hovering = this->IsHovering();
    moved = this->GetNumberOfPixelsMoved(ev);
  }

  bool OnPress(const Ev &ev) override
  {
    Record("P", ev);
    LabelPickKind pick = this->GetLabelPickKind(ev);
    if (pick != NO_LABEL_PICK)
      this->PickLabelAt(pick, m_XSlice);
    return ev.button == button && this->IsOverFullLayer();
  }
  bool OnMove(const Ev &ev) override { Record("M", ev); return this->IsDragging(); }
  bool OnRelease(const Ev &ev) override { Record("R", ev); return this->IsDragging(); }
  bool OnWheel(const Ev &ev) override { Record("W", ev); return false; }
};

// Send an event at a position
static bool send(RecordingMode *mode, Ev::Type type, const Vector2d &x, Ev::Button button = Ev::NO_BUTTON,
                 int modifiers = Ev::NO_MODIFIER)
{
  return mode->ProcessEvent(Ev(type, x, button, modifiers));
}

// Where the middle of a voxel is drawn, in logical pixels from the top left
// corner of the view, when the view is not tiled
static Vector2d VoxelOnScreen(GenericSliceModel *sm, const Vector3i &voxel)
{
  Vector2d w = sm->MapSliceToWindow(sm->MapImageToSlice(to_double(voxel) + Vector3d(0.5)));
  return Vector2d(w[0] / 2, 200 - w[1] / 2);
}

int main(int argc, char *argv[])
{
  if (argc < 3)
  {
    std::cerr << "Usage: " << argv[0] << " <testdata_dir> <temp_dir>" << std::endl;
    return EXIT_FAILURE;
  }

  std::string datadir = argv[1];
  std::string tmpdir = std::string(argv[2]) + "/SliceInteractionTest";
  itksys::SystemTools::RemoveADirectory(tmpdir);
  itksys::SystemTools::MakeDirectory(tmpdir);

  DummySystemInfoDelegate sidel(argv[0], tmpdir);
  SystemInterface::SetSystemInfoDelegate(&sidel);
  DummyColorMapPresetNameSource color_map_source;
  ColorMap::SetColorMapPresetNameSource(&color_map_source);

  try
  {
    SmartPtr<GlobalUIModel> gui = GlobalUIModel::New();
    IRISApplication        *driver = gui->GetDriver();
    IRISWarningList         wl;

    SmartPtr<RecordingMode> mode = RecordingMode::New();
    GenericSliceModel      *sm = gui->GetSliceModel(0);
    mode->SetParentModel(sm);

    std::cout << "No image" << std::endl;
    check(!send(mode, Ev::PRESS, Vector2d(150, 100), Ev::LEFT) && mode->log == "P" && !mode->full,
          "a press without an image is over nothing");
    send(mode, Ev::RELEASE, Vector2d(150, 100), Ev::LEFT);

    SmartPtr<DummyViewportReporter> reporter = DummyViewportReporter::New();
    for (unsigned int i = 0; i < 3; i++)
      gui->GetSliceModel(i)->SetSizeReporter(reporter);
    driver->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), MAIN_ROLE, wl);
    driver->OpenImage((datadir + "/MRIcrop-seg.gipl.gz").c_str(), LABEL_ROLE, wl);
    driver->SetCursorPosition(Vector3i(39, 55, 32));
    for (unsigned int i = 0; i < 3; i++)
      gui->GetSliceModel(i)->Update();
    gui->GetSliceCoordinator()->Update();
    gui->GetSliceCoordinator()->ResetViewToFitInAllWindows();

    // Two voxels in the slice
    Vector3i va = to_int(sm->MapSliceToImage(sm->MapImageToSlice(Vector3d(39.5, 55.5, 32.5))));
    Vector3d sb = sm->MapImageToSlice(to_double(va) + Vector3d(0.5));
    sb[0] += 10;
    sb[1] += 6;
    Vector3i vb = to_int(sm->MapSliceToImage(sb));
    Vector2d a = VoxelOnScreen(sm, va), b = VoxelOnScreen(sm, vb);
    auto voxel = [sm](const Vector3d &x) { return to_int(sm->MapSliceToImage(x)); };

    std::cout << "Click and drag" << std::endl;
    mode->log = "";
    check(!send(mode, Ev::MOVE, a) && mode->hovering && !mode->dragging, "a move without a button hovers");
    check(voxel(mode->x_slice) == va && mode->full && !mode->thumb, "over the voxel that is drawn there");
    check(send(mode, Ev::PRESS, a, Ev::LEFT) && !mode->dragging, "a press over the image is used");
    check(send(mode, Ev::MOVE, b) && mode->dragging && !mode->hovering, "and then a move is a drag");
    check(voxel(mode->x_slice) == vb && voxel(mode->x_press) == va, "from one voxel to the other");
    check(std::abs(mode->moved - (b - a).magnitude()) < 1e-9, "with the distance in logical pixels");
    check(send(mode, Ev::RELEASE, b, Ev::LEFT) && mode->dragging, "the release is part of the drag");
    check(!send(mode, Ev::MOVE, a) && mode->hovering, "after it, moves hover again");

    std::cout << "Presses that are not used" << std::endl;
    check(!send(mode, Ev::PRESS, a, Ev::RIGHT), "a right press is not used");
    check(!send(mode, Ev::MOVE, b) && !mode->dragging && !mode->hovering, "a move after it is not a drag");
    check(voxel(mode->x_press) == va, "and the last press that was used is remembered");
    send(mode, Ev::RELEASE, b, Ev::RIGHT);

    std::cout << "Double click" << std::endl;
    mode->log = "";
    send(mode, Ev::PRESS, a, Ev::LEFT);
    send(mode, Ev::RELEASE, a, Ev::LEFT);
    check(send(mode, Ev::DOUBLE_CLICK, a, Ev::LEFT) && mode->log == "PRP", "it is another press");
    check(!send(mode, Ev::MOVE, b) && !mode->dragging, "but does not start a drag");
    send(mode, Ev::RELEASE, b, Ev::LEFT);

    std::cout << "Option+click" << std::endl;
    mode->log = "";
    check(send(mode, Ev::PRESS, a, Ev::LEFT, Ev::ALT), "is used like any other click");
    send(mode, Ev::RELEASE, a, Ev::LEFT, Ev::ALT);
    mode->SetPass(true);
    mode->log = "";
    check(!send(mode, Ev::PRESS, a, Ev::LEFT, Ev::ALT) && !send(mode, Ev::MOVE, b) &&
            !send(mode, Ev::RELEASE, b, Ev::LEFT) && mode->log.empty(),
          "goes to the next mode if asked, with the rest of its drag");
    check(send(mode, Ev::PRESS, a, Ev::LEFT, Ev::ALT | Ev::SHIFT), "but not with another modifier");
    send(mode, Ev::RELEASE, a, Ev::LEFT);
    mode->SetPass(false);

    std::cout << "Picking labels" << std::endl;
    GlobalState       *gs = driver->GetGlobalState();
    LabelPickingModel *picker = gui->GetLabelPickingModel();
    LabelType          label = 0;
    Vector3i           vl;
    for (int d = -30; d <= 30 && !label; d++)
      for (int e = -30; e <= 30 && !label; e++)
      {
        Vector3d x = sm->MapImageToSlice(to_double(va) + Vector3d(0.5));
        x[0] += d;
        x[1] += e;
        vl = voxel(x);
        label = picker->GetLabelAtVoxel(vl);
      }
    check(label != 0, "there is a label in the slice (" + std::to_string(label) + ")");
    Vector2d l = VoxelOnScreen(sm, vl);
    auto click = [&](const Vector2d &x, Ev::Button button, int modifiers) {
      send(mode, Ev::PRESS, x, button, modifiers);
      send(mode, Ev::RELEASE, x, button, modifiers);
    };
    gs->SetDrawingColorLabel(0);
    click(l, Ev::RIGHT, Ev::CTRL);
    click(l, Ev::LEFT, Ev::CTRL | Ev::ALT);
    click(l, Ev::LEFT, Ev::NO_MODIFIER);
    check(gs->GetDrawingColorLabel() == 0, "other clicks do not pick it");
    click(l, Ev::LEFT, Ev::CTRL);
    check(gs->GetDrawingColorLabel() == label, "Ctrl+click makes it active");
    gs->SetDrawingColorLabel(0);
    click(l, Ev::LEFT, Ev::CTRL | Ev::SHIFT);
    check(gs->GetDrawOverFilter() == DrawOverFilter(PAINT_OVER_ONE, label), "Shift+Ctrl+click paints over it");
    gs->SetDrawingColorLabel(label);
    click(Vector2d(2, 100), Ev::LEFT, Ev::CTRL);
    check(mode->full && gs->GetDrawingColorLabel() == label, "next to the image there is nothing to pick");

    std::cout << "Mouse cursor" << std::endl;
    int  n_events = 0;
    auto counter = itk::CStyleCommand::New();
    counter->SetCallback([](itk::Object *, const itk::EventObject &, void *n) { (*static_cast<int *>(n))++; });
    counter->SetClientData(&n_events);
    mode->AddObserver(SliceInteractionModel::MouseCursorChangeEvent(), counter);
    mode->SetMouseCursor(MOUSE_CURSOR_OPEN_HAND);
    mode->SetMouseCursor(MOUSE_CURSOR_OPEN_HAND);
    check(n_events == 1 && mode->GetMouseCursor() == MOUSE_CURSOR_OPEN_HAND, "announced when it changes");

    std::cout << "Passing events along the modes" << std::endl;
    SliceInteractionCoordinator *sic = gui->GetSliceInteractionCoordinator(0);
    check(!sic->ProcessEvent(Ev(Ev::PRESS, a, Ev::LEFT)) && !sic->GetActiveMode(),
          "without modes, no event is used");
    SmartPtr<RecordingMode> thumbs = RecordingMode::New(), cross = RecordingMode::New(),
                            brush = RecordingMode::New();
    for (RecordingMode *m : { thumbs.GetPointer(), cross.GetPointer(), brush.GetPointer() })
      m->SetParentModel(sm);
    thumbs->button = Ev::MIDDLE;
    cross->button = Ev::RIGHT;
    brush->SetPass(true);
    sic->SetThumbnailMode(thumbs);
    sic->SetMode(CROSSHAIRS_MODE, cross);
    sic->SetMode(PAINTBRUSH_MODE, brush);

    // Click, and say which modes got the press, and whether it was used
    auto chain = [&](Ev::Button button, int modifiers = Ev::NO_MODIFIER) {
      thumbs->log = brush->log = cross->log = "";
      bool        used = sic->ProcessEvent(Ev(Ev::PRESS, a, button, modifiers));
      std::string got;
      got += std::string(thumbs->log.size(), 'T') + std::string(brush->log.size(), 'B') +
             std::string(cross->log.size(), 'C') + (used ? "+" : "-");
      sic->ProcessEvent(Ev(Ev::RELEASE, a, button, modifiers));
      return got;
    };
    gs->SetToolbarMode(CROSSHAIRS_MODE);
    check(chain(Ev::MIDDLE) == "T+", "the thumbnails come first");
    check(chain(Ev::RIGHT) == "TC+", "then the crosshairs, once, in crosshairs mode");
    gs->SetToolbarMode(PAINTBRUSH_MODE);
    check(sic->GetActiveMode() == brush && chain(Ev::LEFT) == "TB+", "the paintbrush uses a click");
    check(chain(Ev::RIGHT) == "TBC+", "the crosshairs get what it does not use");
    check(chain(Ev::LEFT, Ev::ALT) == "TC-", "and an Option+click");
    gs->SetToolbarMode(POLYGON_DRAWING_MODE);
    check(!sic->GetActiveMode() && chain(Ev::RIGHT) == "TC+", "a tool without a mode is skipped");

    n_events = 0;
    sic->AddObserver(SliceInteractionModel::MouseCursorChangeEvent(), counter);
    brush->SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
    check(n_events == 0 && sic->GetMouseCursor() == MOUSE_CURSOR_DEFAULT,
          "the mouse cursor of a mode that is not active is not shown");
    gs->SetToolbarMode(PAINTBRUSH_MODE);
    check(n_events > 0 && sic->GetMouseCursor() == MOUSE_CURSOR_POINTING_HAND, "until its tool is selected");
    n_events = 0;
    brush->SetMouseCursor(MOUSE_CURSOR_DEFAULT);
    check(n_events == 1 && sic->GetMouseCursor() == MOUSE_CURSOR_DEFAULT, "and then its changes are too");

    n_events = 0;
    sic->AddObserver(SliceInteractionModel::InteractionWarningEvent(), counter);
    cross->Warn(IRISWarning("Something is wrong"));
    check(n_events == 1 && std::string(sic->GetLastWarning().what()).find("wrong") != std::string::npos,
          "warnings are passed on");
    sic->SetMode(PAINTBRUSH_MODE, nullptr);
    n_events = 0;
    brush->SetMouseCursor(MOUSE_CURSOR_OPEN_HAND);
    brush->Warn(IRISWarning("Too late"));
    check(n_events == 0, "but not from a mode that was taken out");
    sic->SetThumbnailMode(nullptr);
    sic->SetMode(CROSSHAIRS_MODE, nullptr);
    gs->SetToolbarMode(CROSSHAIRS_MODE);

    // A second layer is shown as a thumbnail, or next to the first one
    std::cout << "Thumbnails" << std::endl;
    driver->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), OVERLAY_ROLE, wl);
    sm->Update();
    send(mode, Ev::MOVE, Vector2d(150, 100));
    check(mode->full && !mode->thumb, "the middle of the view is the large layer");
    bool found = false;
    for (int y = 2; y < 200 && !found; y += 4)
    {
      send(mode, Ev::WHEEL, Vector2d(285, y));
      found = mode->thumb && !mode->full;
    }
    check(found, "there is a thumbnail on the right, also for the wheel");

    // With four layers, there are two rows and two columns
    std::cout << "Tiled layers" << std::endl;
    for (int i = 0; i < 2; i++)
      driver->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), OVERLAY_ROLE, wl);
    DisplayLayoutModel *dlm = gui->GetDisplayLayoutModel();
    dlm->GetSliceViewLayerLayoutModel()->SetValue(LAYOUT_TILED);
    dlm->Update();
    sm->Update();
    sm->ResetViewToFit();
    Vector2ui tiling = dlm->GetSliceViewLayerTilingModel()->GetValue(), size = sm->GetSize();
    check(tiling == Vector2ui(2, 2) && size == Vector2ui(300, 200), "the view has two by two cells");

    // Where the voxel is drawn in a cell, in logical pixels from the top left
    Vector2d w = sm->MapSliceToWindow(sm->MapImageToSlice(to_double(va) + Vector3d(0.5)));
    auto in_cell = [&](int row, int col) {
      return Vector2d((col * 300.0 + w[0]) / 2, (row * 200.0 + 200.0 - w[1]) / 2);
    };
    ImageWrapperBase *main = driver->GetCurrentImageData()->GetMain();
    for (int row = 0; row < 2; row++)
      for (int col = 0; col < 2; col++)
      {
        send(mode, Ev::MOVE, in_cell(row, col));
        check(voxel(mode->x_slice) == va && mode->full && (mode->layer == main) == (row + col == 0),
              "the voxel is found in row " + std::to_string(row) + ", column " + std::to_string(col));
      }

    send(mode, Ev::PRESS, in_cell(0, 0), Ev::LEFT);
    send(mode, Ev::MOVE, in_cell(1, 1));
    Vector3d away = sm->MapWindowToSlice(Vector2d(w[0] + 300, w[1] - 200)) - mode->x_slice;
    check(std::abs(away[0]) < 1.0 && std::abs(away[1]) < 1.0, "a drag to another cell goes on in the first one");
    send(mode, Ev::RELEASE, in_cell(1, 1), Ev::LEFT);
  }
  catch (std::exception &exc)
  {
    std::cerr << "Exception: " << exc.what() << std::endl;
    return EXIT_FAILURE;
  }

  std::cout << (n_failures ? "FAILED: " + std::to_string(n_failures) + " check(s)" : "PASSED") << std::endl;
  return n_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
