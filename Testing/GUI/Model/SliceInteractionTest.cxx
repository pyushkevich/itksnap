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
//
// And it checks what dragging with each button, pinching, the wheel and the
// keys do in the crosshairs and zoom/pan modes, over the thumbnails, and when
// editing the region of interest and registering by hand.

#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "GenericSliceModel.h"
#include "ImageWrapperBase.h"
#include "DisplayLayoutModel.h"
#include "GlobalState.h"
#include "LabelPickingModel.h"
#include "InteractiveRegistrationModel.h"
#include "RegistrationModel.h"
#include "SnakeROIModel.h"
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

// The crosshairs and zoom/pan modes, with the events sent as a view does. The
// voxels are two that are in the slice
static void TestCrosshairsAndZoomPan(GlobalUIModel *gui, const Vector3i &va, const Vector3i &vb)
{
  IRISApplication             *driver = gui->GetDriver();
  GlobalState                 *gs = driver->GetGlobalState();
  GenericSliceModel           *sm = gui->GetSliceModel(0);
  SliceInteractionCoordinator *sic = gui->GetSliceInteractionCoordinator(0);

  auto send = [sic](Ev::Type type, const Vector2d &x, Ev::Button button = Ev::NO_BUTTON,
                    int modifiers = Ev::NO_MODIFIER) { return sic->ProcessEvent(Ev(type, x, button, modifiers)); };
  auto drag = [&](const Vector2d &x, const Vector2d &y, Ev::Button button, int modifiers = Ev::NO_MODIFIER) {
    send(Ev::PRESS, x, button, modifiers);
    send(Ev::MOVE, y);
    send(Ev::RELEASE, y, button);
  };
  auto cursor = [driver]() { return driver->GetCursorPosition(); };
  auto on_screen = [sm](const Vector3i &v) { return VoxelOnScreen(sm, v); };
  auto near = [](double x, double y, double tol) { return std::abs(x - y) <= tol; };

  for (ToolbarModeType tool : { CROSSHAIRS_MODE, NAVIGATION_MODE })
  {
    bool cross = tool == CROSSHAIRS_MODE;
    std::cout << (cross ? "Crosshairs mode" : "Zoom/pan mode") << std::endl;
    gs->SetToolbarMode(tool);
    sm->ResetViewToFit();
    Ev::Button cursor_button = cross ? Ev::LEFT : Ev::MIDDLE, pan_button = cross ? Ev::MIDDLE : Ev::LEFT;
    Vector2d   a = on_screen(va), b = on_screen(vb), up = a - Vector2d(0, 20);

    // The last press is somewhere else, which should not matter
    drag(b, b, cursor_button);
    check(cursor() == vb, "a click moves the cursor");
    check(send(Ev::PRESS, a, cursor_button) && cursor() == va, "as soon as the button is pressed");
    check(send(Ev::MOVE, b) && cursor() == vb, "and a drag takes it along");
    check(send(Ev::RELEASE, a, cursor_button) && cursor() == va, "until the release");
    check(!send(Ev::MOVE, b) && cursor() == va, "a move without a button does nothing");

    double zoom = sm->GetViewZoom();
    drag(a, up, Ev::RIGHT);
    check(near(sm->GetViewZoom(), zoom * std::pow(1.02, 40), 0.02 * zoom), "dragging up with the right button zooms in");
    drag(a, a + Vector2d(0, 20), Ev::RIGHT);
    check(near(sm->GetViewZoom(), zoom, 0.03 * zoom) && cursor() == va, "and dragging down zooms out");
    sm->ResetViewToFit();
    drag(a, up, Ev::LEFT, Ev::CTRL);
    check(near(sm->GetViewZoom(), zoom * std::pow(1.02, 40), 0.02 * zoom), "Ctrl and the left button zoom too");
    sm->ResetViewToFit();

    drag(a, b, pan_button);
    Vector2d moved = on_screen(va);
    check(near(moved[0], b[0], 1) && near(moved[1], b[1], 1) && cursor() == va && sm->GetViewZoom() == zoom,
          "dragging with the pan button moves the image along");
    sm->ResetViewToFit();
    drag(a, b, Ev::LEFT, Ev::ALT);
    check(cross ? cursor() == va && near(on_screen(va)[0], b[0], 1) : cursor() == vb,
          "Alt and the left button are the middle button");
    sm->ResetViewToFit();
    driver->SetCursorPosition(va);

    gs->SetDrawingColorLabel(0);
    LabelType label = gui->GetLabelPickingModel()->GetLabelAtVoxel(vb);
    drag(b, b + Vector2d(2, 0), Ev::LEFT, Ev::CTRL);
    check(label != 0 && gs->GetDrawingColorLabel() == label && cursor() == va && sm->GetViewZoom() == zoom,
          "Ctrl+click picks the label instead");
  }

  std::cout << "Pinching, the wheel and the keys" << std::endl;
  gs->SetToolbarMode(CROSSHAIRS_MODE);
  double zoom = sm->GetViewZoom();
  Ev     pinch(Ev::PINCH_BEGIN, Vector2d(150, 100));
  sic->ProcessEvent(pinch);
  pinch.type = Ev::PINCH_UPDATE;
  pinch.pinch_scale = 1.5;
  sic->ProcessEvent(pinch);
  pinch.type = Ev::PINCH_END;
  pinch.pinch_scale = 2.0;
  check(sic->ProcessEvent(pinch) && near(sm->GetViewZoom(), 2 * zoom, 0.02 * zoom), "a pinch zooms by its scale");
  sm->ResetViewToFit();

  Ev wheel(Ev::WHEEL, Vector2d(150, 100));
  wheel.wheel = Vector2d(0, 120);
  check(!sic->ProcessEvent(wheel) && cursor() == va, "the wheel is left to the view");
  wheel.modifiers = Ev::SHIFT;
  check(!sic->ProcessEvent(wheel), "also with Shift, if there are no components or time points");

  // One voxel to the right on the screen
  Vector2d x0 = on_screen(va);
  auto     key = [&](SliceKeyEvent::Key k, int modifiers = Ev::NO_MODIFIER) {
    return sic->ProcessKeyEvent(SliceKeyEvent(k, modifiers));
  };
  key(SliceKeyEvent::KEY_RIGHT);
  Vector2d x1 = on_screen(cursor());
  check((cursor() - va).inf_norm() == 1 && x1[0] > x0[0] && near(x1[1], x0[1], 1e-6), "the right key moves the cursor");
  key(SliceKeyEvent::KEY_LEFT);
  key(SliceKeyEvent::KEY_UP, Ev::SHIFT);
  check((cursor() - va).inf_norm() == 5 && on_screen(cursor())[1] < x0[1], "by five voxels with Shift");
  driver->SetCursorPosition(va);
  key(SliceKeyEvent::KEY_PAGE_UP);
  Vector2d x2 = on_screen(cursor());
  check((cursor() - va).inf_norm() == 1 && near(x2[0], x0[0], 1e-6), "Page Up goes to the next slice");
  driver->SetCursorPosition(va);
  key(SliceKeyEvent::KEY_RIGHT, Ev::CTRL);
  check(cursor() == va && !near(on_screen(va)[0], x0[0], 5), "with Ctrl, the arrow keys pan the view");
  sm->ResetViewToFit();
}

// Shift and the wheel, for an image with components and one with time points
static void TestShiftWheel(GlobalUIModel *gui, const std::string &datadir)
{
  std::cout << "Shift and the wheel" << std::endl;
  IRISApplication             *driver = gui->GetDriver();
  SliceInteractionCoordinator *sic = gui->GetSliceInteractionCoordinator(0);
  IRISWarningList              wl;
  auto                         turn = [sic](double amount) {
    Ev ev(Ev::WHEEL, Vector2d(150, 100), Ev::NO_BUTTON, Ev::SHIFT);
    ev.wheel = Vector2d(amount, 0);
    return sic->ProcessEvent(ev);
  };

  driver->OpenImage((datadir + "/img4d_11f.nii.gz").c_str(), MAIN_ROLE, wl);
  for (unsigned int i = 0; i < 3; i++)
    gui->GetSliceModel(i)->Update();
  driver->SetCursorTimePoint(3);
  check(turn(-240) && driver->GetCursorTimePoint() == 1, "goes through time points");
  check(turn(60) && driver->GetCursorTimePoint() == 1 && turn(60) && driver->GetCursorTimePoint() == 2,
        "adding up small turns");
  turn(-1200);
  check(driver->GetCursorTimePoint() == 0, "and stops at the first one");
}

// The thumbnails, the region of interest, and registration by hand
static void TestThumbnailsROIAndRegistration(GlobalUIModel *gui, const std::string &datadir)
{
  IRISApplication             *driver = gui->GetDriver();
  GlobalState                 *gs = driver->GetGlobalState();
  GenericSliceModel           *sm = gui->GetSliceModel(0);
  SliceInteractionCoordinator *sic = gui->GetSliceInteractionCoordinator(0);
  IRISWarningList              wl;
  driver->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), MAIN_ROLE, wl);
  driver->SetCursorPosition(Vector3i(39, 55, 32));
  for (unsigned int i = 0; i < 3; i++)
    gui->GetSliceModel(i)->Update();
  gui->GetSliceCoordinator()->Update();
  gui->GetSliceCoordinator()->ResetViewToFitInAllWindows();

  auto send = [sic](Ev::Type type, const Vector2d &x, Ev::Button button = Ev::NO_BUTTON,
                    int modifiers = Ev::NO_MODIFIER) { return sic->ProcessEvent(Ev(type, x, button, modifiers)); };
  auto drag = [&](const Vector2d &x, const Vector2d &y, int modifiers = Ev::NO_MODIFIER) {
    send(Ev::MOVE, x);
    bool used = send(Ev::PRESS, x, Ev::LEFT, modifiers);
    send(Ev::MOVE, (x + y) * 0.5);
    send(Ev::MOVE, y);
    send(Ev::RELEASE, y, Ev::LEFT);
    return used;
  };
  auto on_screen = [sm](const Vector3d &x) {
    Vector2d w = sm->MapSliceToWindow(x);
    return Vector2d(w[0] / 2, 200 - w[1] / 2);
  };

  std::cout << "Region of interest" << std::endl;
  gs->SetToolbarMode(ROI_MODE);
  SnakeROIModel *roi = gui->GetSnakeROIModel(0);
  roi->ResetROI();
  auto     full = gs->GetSegmentationROI();
  Vector3d corner[2];
  roi->GetSystemROICorners(corner);
  Vector3d mid = (corner[0] + corner[1]) * 0.5, edge = mid, to = mid, change;
  edge[0] = corner[0][0];
  to[0] = edge[0] + (corner[1][0] - corner[0][0]) * 0.25;
  send(Ev::MOVE, on_screen(edge));
  SnakeROISideSelectionState h = roi->GetHighlight();
  check(h.Highlighted[1][0] && !h.Highlighted[1][1] && !h.Highlighted[0][0], "the edge under the mouse is highlighted");
  send(Ev::LEAVE, on_screen(edge));
  h = roi->GetHighlight();
  check(!h.AnyHighlighted(), "until the mouse leaves");
  Vector3i cursor = driver->GetCursorPosition();
  drag(on_screen(edge), on_screen(to), Ev::ALT);
  check(gs->GetSegmentationROI() == full && driver->GetCursorPosition() != cursor, "Option+drag moves the cursor instead");
  drag(on_screen(edge), on_screen(to));
  Vector3d moved[2];
  roi->GetSystemROICorners(moved);
  check(std::abs(moved[0][0] - to[0]) <= 1.0 && (moved[1] - corner[1]).magnitude() < 1e-6 &&
          std::abs(moved[0][1] - corner[0][1]) < 1e-6,
        "dragging an edge moves only that edge");
  roi->ResetROI();

  std::cout << "Zoom thumbnail" << std::endl;
  gs->SetToolbarMode(PAINTBRUSH_MODE);
  sm->SetViewZoom(sm->GetViewZoom() * 4);
  sm->ComputeThumbnailProperties();
  Vector2i tp = sm->GetZoomThumbnailPosition(), ts = sm->GetZoomThumbnailSize();
  Vector2d t((tp[0] + ts[0] / 2) / 2.0, 200 - (tp[1] + ts[1] / 2) / 2.0);
  auto     before = sm->GetViewPosition();
  check(sm->IsThumbnailOn() && drag(t, t + Vector2d(5, 3)), "a press in it is used, whatever the tool");
  auto   after = sm->GetViewPosition();
  double zoom = sm->GetThumbnailZoom();
  check(std::abs(std::abs(after[0] - before[0]) - 10 / zoom) < 1.5 / zoom &&
          std::abs(std::abs(after[1] - before[1]) - 6 / zoom) < 1.5 / zoom,
        "and dragging moves the view as far");
  sm->ResetViewToFit();

  std::cout << "Layer thumbnails" << std::endl;
  driver->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), OVERLAY_ROLE, wl);
  gui->GetDisplayLayoutModel()->Update();
  sm->Update();
  ImageWrapperBase *main = driver->GetCurrentImageData()->GetMain();
  gs->SetSelectedLayerId(main->GetUniqueId());
  Vector2d on_thumb(-1, -1);
  for (int y = 2; y < 200 && on_thumb[0] < 0; y += 4)
  {
    bool              thumb = false;
    ImageWrapperBase *layer = sm->GetContextLayerAtPosition(285, 200 - y, thumb);
    if (layer && thumb && layer != main)
      on_thumb = Vector2d(285, y);
  }
  send(Ev::MOVE, on_thumb);
  unsigned long other = sm->GetHoveredImageLayerId();
  check(on_thumb[0] > 0 && other != main->GetUniqueId() && sm->GetHoveredImageIsThumbnail(),
        "the layer under the mouse is known");
  send(Ev::LEAVE, on_thumb);
  check(sm->GetHoveredImageLayerId() == -1ul && !sm->GetHoveredImageIsThumbnail(), "until the mouse leaves");
  send(Ev::MOVE, on_thumb);
  check(send(Ev::PRESS, on_thumb, Ev::LEFT) && gs->GetSelectedLayerId() == other, "a click selects the layer");
  check(sm->GetHoveredImageLayerId() == -1ul, "and it is not hovered over until the mouse moves");
  send(Ev::RELEASE, on_thumb, Ev::LEFT);

  std::cout << "Registration" << std::endl;
  gs->SetToolbarMode(REGISTRATION_MODE);
  sm->Update();
  InteractiveRegistrationModel *irm = gui->GetInteractiveRegistrationModel(0);
  RegistrationModel            *rm = gui->GetRegistrationModel();
  rm->GetMovingLayerModel()->SetValue(other);
  Vector3d center = sm->MapImageToSlice(to_double(rm->GetRotationCenter()));
  Vector2d c = on_screen(center);
  auto     tran = [rm]() { return rm->GetTranslationModel()->GetValue(); };
  auto     rot = [rm]() { return rm->GetEulerAnglesModel()->GetValue(); };
  Vector3d t0 = tran(), r0 = rot();
  check(drag(c, c + Vector2d(10, 6)) && (tran() - t0).magnitude() > 1.0 && (rot() - r0).magnitude() < 1e-6,
        "dragging the moving image translates it");
  Vector2d ring(-1, -1);
  for (int x = 4; x < 140 && ring[0] < 0; x++)
  {
    send(Ev::MOVE, c + Vector2d(x, 0));
    if (irm->IsHoveringOverRotationWidget())
      ring = c + Vector2d(x + 2, 0);
  }
  r0 = rot();
  check(ring[0] > 0 && drag(ring, ring + Vector2d(0, 15)) && (rot() - r0).magnitude() > 1.0,
        "and dragging the ring rotates it");
  gs->SetSelectedLayerId(main->GetUniqueId());
  gs->SetToolbarMode(CROSSHAIRS_MODE);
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

    TestCrosshairsAndZoomPan(gui, va, vl);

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
    sic->SetThumbnailMode(nullptr);
    sic->SetMode(CROSSHAIRS_MODE, nullptr);
    sic->SetMode(NAVIGATION_MODE, nullptr);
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

    SmartPtr<GlobalUIModel> gui4d = GlobalUIModel::New();
    for (unsigned int i = 0; i < 3; i++)
      gui4d->GetSliceModel(i)->SetSizeReporter(reporter);
    TestShiftWheel(gui4d, datadir);

    SmartPtr<GlobalUIModel> gui_modes = GlobalUIModel::New();
    for (unsigned int i = 0; i < 3; i++)
      gui_modes->GetSliceModel(i)->SetSizeReporter(reporter);
    TestThumbnailsROIAndRegistration(gui_modes, datadir);
  }
  catch (std::exception &exc)
  {
    std::cerr << "Exception: " << exc.what() << std::endl;
    return EXIT_FAILURE;
  }

  std::cout << (n_failures ? "FAILED: " + std::to_string(n_failures) + " check(s)" : "PASSED") << std::endl;
  return n_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
