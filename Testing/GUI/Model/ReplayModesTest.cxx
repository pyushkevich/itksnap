// Test: 4D replay is only allowed in the crosshairs and zoom/pan modes. The
// other modes edit the segmentation, draw on the image or register it at the
// current time point, which shouldn't change under them (#217: the AI brush's
// popup and its wait for the server process events, and so would let replay
// change the time point).
//
// We check that going into each of those modes turns replay off, that the
// replay model is invalid there (which deactivates the replay button) and
// that replay can't be turned back on, that the views hear about it, that
// the crosshairs and zoom/pan modes allow replay again, and that running
// automatic registration turns replay off whatever the mode.

#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "GlobalState.h"
#include "ImageWrapperBase.h"
#include "RegistrationModel.h"
#include "ImageIODelegates.h"
#include "IRISException.h"
#include "SystemInterface.h"
#include "ColorMap.h"
#include "UIReporterDelegates.h"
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

static int n_failures = 0;

static void check(bool condition, const std::string &what)
{
  std::cout << (condition ? "  ok    " : "  FAIL  ") << what << std::endl;
  if (!condition)
    n_failures++;
}

} // namespace

int ReplayModesTest(int argc, char *argv[])
{
  if (argc < 3)
  {
    std::cerr << "Usage: " << argv[0] << " ReplayModesTest <testdata_dir> <temp_dir>" << std::endl;
    return EXIT_FAILURE;
  }

  std::string datadir = argv[1];
  std::string tmpdir = std::string(argv[2]) + "/ReplayModesTest";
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
    GlobalState            *gs = driver->GetGlobalState();
    IRISWarningList         wl;

    // A 4D image (38 x 35 x 38 x 11)
    std::string fn_img = datadir + "/img4d_11f.nii.gz";
    driver->OpenImage(fn_img.c_str(), MAIN_ROLE, wl);
    check(driver->GetNumberOfTimePoints() == 11, "the image has 11 time points");

    // Whether the replay model is valid, i.e., whether the button is active
    auto valid = [&]() {
      bool value;
      return gs->Get4DReplayModel()->GetValueAndDomain(value, nullptr);
    };

    // The views (the replay button and the window's timer) listen to these
    int n_events = 0;
    gs->Get4DReplayModel()->AddObserver(ValueChangedEvent(), [&](const itk::EventObject &) { n_events++; });

    std::cout << "Modes that allow replay" << std::endl;
    check(gs->GetToolbarMode() == CROSSHAIRS_MODE && valid(), "replay is allowed in crosshairs mode");
    gs->Set4DReplay(true);
    check(gs->Get4DReplay(), "and can be turned on");
    gs->SetToolbarMode(NAVIGATION_MODE);
    check(gs->Get4DReplay() && valid(), "zoom/pan mode keeps it on");

    std::cout << "Modes that don't" << std::endl;
    std::pair<ToolbarModeType, const char *> modes[] = {
      { PAINTBRUSH_MODE, "paintbrush" },       { POLYGON_DRAWING_MODE, "polygon" },
      { ROI_MODE, "ROI (active contour)" },    { ANNOTATION_MODE, "annotation" },
      { REGISTRATION_MODE, "registration" } };
    for (const auto &m : modes)
    {
      gs->SetToolbarMode(CROSSHAIRS_MODE);
      gs->Set4DReplay(true);
      n_events = 0;
      gs->SetToolbarMode(m.first);
      check(!gs->Get4DReplay() && !valid() && n_events > 0,
            std::string(m.second) + " mode turns replay off, its model is invalid, and the views hear about it");
      gs->Set4DReplay(true);
      bool toggled = gs->Toggle4DReplay();
      check(!gs->Get4DReplay() && !toggled, std::string("  and it can't be turned back on in ") + m.second + " mode");
    }

    std::cout << "Back to crosshairs" << std::endl;
    n_events = 0;
    gs->SetToolbarMode(CROSSHAIRS_MODE);
    check(valid() && !gs->Get4DReplay() && n_events > 0,
          "going back to crosshairs mode allows replay again (the button is told), but doesn't turn it on");
    check(gs->Toggle4DReplay() && gs->Get4DReplay(), "and the shortcut turns it on");

    std::cout << "Automatic registration" << std::endl;
    // The same image as the moving layer, registered in crosshairs mode, as
    // the registration dialog lets you do. Only the coarsest level is run, to
    // keep it quick
    driver->OpenImage(fn_img.c_str(), OVERLAY_ROLE, wl);
    RegistrationModel *reg = gui->GetRegistrationModel();
    reg->GetMovingLayerModel()->SetValue(driver->GetCurrentImageData()->GetLastOverlay()->GetUniqueId());
    reg->SetFinestResolutionLevel(reg->GetCoarsestResolutionLevel());
    gs->SetToolbarMode(CROSSHAIRS_MODE);
    gs->Set4DReplay(true);
    check(gs->Get4DReplay() && reg->GetMovingLayerWrapper() != nullptr, "replay is on, and a moving layer is selected");
    reg->RunAutoRegistration();
    check(!gs->Get4DReplay() && valid(), "running registration turns replay off, though crosshairs mode allows it");
  }
  catch (std::exception &exc)
  {
    std::cerr << "Exception: " << exc.what() << std::endl;
    return EXIT_FAILURE;
  }

  std::cout << (n_failures ? "FAILED: " + std::to_string(n_failures) + " check(s)" : "PASSED") << std::endl;
  return n_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
