// Test: zooming in and out with the keyboard, and panning (#324).
//
// Zoom In and Zoom Out step through a series of round zoom levels in all
// views. In each view the cursor stays in the same place on the screen if it
// is in view; otherwise the center of the view stays put. Ctrl+arrow keys pan
// the view by a fraction of its size. This test checks, with a viewport that
// has twice as many pixels as logical pixels (like a Retina screen), that:
//
//   - the zoom levels go up and down the series, in logical pixels, and
//     zooming out goes past the level that fits the image
//   - the cursor keeps its place on the screen when it is in view
//   - the center of the view stays put when the cursor is not in view
//   - panning moves the view by the given fraction of its size

#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "GenericSliceModel.h"
#include "SliceWindowCoordinator.h"
#include "UIReporterDelegates.h"
#include "ImageIODelegates.h"
#include "IRISException.h"
#include "SystemInterface.h"
#include "ColorMap.h"
#include "itksys/SystemTools.hxx"
#include <iostream>

namespace
{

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

static std::string str(double x)
{
  std::ostringstream oss;
  oss << x;
  return oss.str();
}

static std::string str(const Vector2d &v)
{
  return str(v[0]) + "," + str(v[1]);
}

// Where the cursor (the middle of its voxel) is drawn in a view
static Vector2d CursorOnScreen(GenericSliceModel *sm)
{
  Vector3i cursor = sm->GetDriver()->GetCursorPosition();
  return sm->MapSliceToWindow(sm->MapImageToSlice(to_double(cursor) + Vector3d(0.5)));
}

} // namespace

int ZoomShortcutsTest(int argc, char *argv[])
{
  if (argc < 3)
  {
    std::cerr << "Usage: " << argv[0] << " ZoomShortcutsTest <testdata_dir> <temp_dir>" << std::endl;
    return EXIT_FAILURE;
  }

  std::string datadir = argv[1];
  std::string tmpdir = std::string(argv[2]) + "/ZoomShortcutsTest";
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
    SliceWindowCoordinator *swc = gui->GetSliceCoordinator();
    IRISWarningList         wl;

    // The slice views need to know the size of their viewport
    SmartPtr<DummyViewportReporter> reporter = DummyViewportReporter::New();
    for (unsigned int i = 0; i < 3; i++)
      gui->GetSliceModel(i)->SetSizeReporter(reporter);

    driver->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), MAIN_ROLE, wl);
    for (unsigned int i = 0; i < 3; i++)
      gui->GetSliceModel(i)->Update();
    swc->Update();

    swc->SetLinkedZoom(true);
    swc->ResetViewToFitInAllWindows();
    GenericSliceModel *sm = gui->GetSliceModel(0);
    double zfit = sm->GetViewZoomInLogicalPixels();
    std::cout << "Fit zoom " << zfit << " logical pixels per mm" << std::endl;
    check(sm->IsSliceInitialized() && zfit > 0, "the slice views are set up");

    std::cout << "The series of zoom levels" << std::endl;
    double cases[][3] = { { 3.34, 4, 3 }, { 4, 5, 3 }, { 8, 10, 6 }, { 10, 12.5, 8 },
                          { 0.8, 1, 0.6 }, { 1.0004, 1.25, 0.8 } };
    for (auto &c : cases)
    {
      double up = SliceWindowCoordinator::GetNextZoomLevel(c[0], true);
      double down = SliceWindowCoordinator::GetNextZoomLevel(c[0], false);
      check(std::abs(up - c[1]) < 1e-9 && std::abs(down - c[2]) < 1e-9,
            str(c[0]) + " goes up to " + str(up) + " and down to " + str(down));
    }

    std::cout << "Zooming in and out" << std::endl;
    double z_in = SliceWindowCoordinator::GetNextZoomLevel(zfit, true);
    swc->ZoomInOrOutInAllWindows(true);
    bool all_in = true;
    for (unsigned int i = 0; i < 3; i++)
      all_in = all_in && std::abs(gui->GetSliceModel(i)->GetViewZoomInLogicalPixels() - z_in) < 1e-9;
    check(all_in, "zooming in takes all views from " + str(zfit) + " to " + str(z_in));
    check(std::abs(sm->GetViewZoom() - 2 * z_in) < 1e-9,
          "the zoom in screen pixels is twice that (" + str(sm->GetViewZoom()) + ")");

    // Zooming out again from there does not stop at the fit on the way
    swc->ZoomInOrOutInAllWindows(false);
    double z_out = sm->GetViewZoomInLogicalPixels();
    check(z_out < zfit && std::abs(z_out - SliceWindowCoordinator::GetNextZoomLevel(zfit, false)) < 1e-9,
          "zooming out from " + str(z_in) + " goes past the fit, to " + str(z_out));

    std::cout << "The cursor keeps its place on the screen" << std::endl;
    swc->ResetViewToFitInAllWindows();
    Vector3i size = to_int(driver->GetCurrentImageData()->GetMain()->GetSize());
    driver->SetCursorPosition(Vector3i(size[0] / 3, size[1] / 4, size[2] * 2 / 3));
    Vector2d uv[3];
    for (unsigned int i = 0; i < 3; i++)
      uv[i] = CursorOnScreen(gui->GetSliceModel(i));
    swc->ZoomInOrOutInAllWindows(true);
    swc->ZoomInOrOutInAllWindows(true);
    for (unsigned int i = 0; i < 3; i++)
    {
      Vector2d uv_after = CursorOnScreen(gui->GetSliceModel(i));
      check((uv_after - uv[i]).inf_norm() < 1e-6,
            "view " + std::to_string(i) + ": the cursor stays at " + str(uv[i]) +
              " (now " + str(uv_after) + ")");
    }

    std::cout << "Panning" << std::endl;
    Vector2d vp = sm->GetViewPosition();
    Vector2d uv0 = CursorOnScreen(sm);
    sm->PanViewByFraction(Vector2d(0.1, -0.5));
    Vector2d shift = CursorOnScreen(sm) - uv0;
    check((shift - Vector2d(-60, 200)).inf_norm() < 1e-6,
          "panning by (0.1, -0.5) moves the image on the screen by " + str(shift) +
            " pixels (expected -60,200)");

    std::cout << "The center stays put when the cursor is not in view" << std::endl;
    sm->PanViewByFraction(Vector2d(1.0, 0.0));
    Vector2d uvc = CursorOnScreen(sm);
    check(uvc[0] < 0 || uvc[0] > 600 || uvc[1] < 0 || uvc[1] > 400,
          "after panning by a whole view, the cursor is out of view (" + str(uvc) + ")");
    vp = sm->GetViewPosition();
    swc->ZoomInOrOutInAllWindows(false);
    check((sm->GetViewPosition() - vp).inf_norm() < 1e-9,
          "zooming out keeps the center of the view at " + str(vp));
  }
  catch (std::exception &exc)
  {
    std::cerr << "Exception: " << exc.what() << std::endl;
    return EXIT_FAILURE;
  }

  std::cout << (n_failures ? "FAILED: " + std::to_string(n_failures) + " check(s)" : "PASSED") << std::endl;
  return n_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
