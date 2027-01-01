// Test: picking the active and paint over labels by clicking on a voxel (#208).
//
// This test checks, with MRIcrop-orig and its segmentation, that:
//
//   - picking the active label on a labeled voxel gives that label, and on
//     background gives the clear label
//   - picking the paint over label on a labeled voxel gives that label
//   - picking the paint over label on background goes back to the mode used
//     last (also when it was set in the label panel), and then goes through
//     clear label, all labels and all visible labels
//   - the mode used last is forgotten when a new main image is loaded
//   - a label that is not in the label table is not picked
//   - a pick never leaves a label painted over itself (clear on clear, or a
//     label on the same label), but changes the other label instead
//   - in free rotation, the label is read through the rotation, like the
//     label under the cursor

#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "LabelImageWrapper.h"
#include "LabelPickingModel.h"
#include "CursorInspectionModel.h"
#include "RegistrationModel.h"
#include "ColorLabelTable.h"
#include "GlobalState.h"
#include "SNAPEvents.h"
#include "UIReporterDelegates.h"
#include "ImageIODelegates.h"
#include "IRISException.h"
#include "SystemInterface.h"
#include "ColorMap.h"
#include "itkCommand.h"
#include "itksys/SystemTools.hxx"
#include <vnl/vnl_math.h>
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

static std::string str(const DrawOverFilter &f)
{
  switch (f.CoverageMode)
  {
    case PAINT_OVER_ALL: return "all labels";
    case PAINT_OVER_VISIBLE: return "all visible labels";
    default: return f.DrawOverLabel ? "label " + std::to_string(f.DrawOverLabel) : "clear label";
  }
}

// Find a voxel with the given label (any non-zero label if label < 0)
static bool FindVoxel(LabelImageWrapper *seg, int label, Vector3i &voxel, LabelType &found)
{
  Vector3ui size = seg->GetSize();
  for (unsigned int z = 0; z < size[2]; z++)
    for (unsigned int y = 0; y < size[1]; y++)
      for (unsigned int x = 0; x < size[0]; x++)
      {
        itk::Index<3> idx = {{ x, y, z }};
        LabelType l = seg->GetVoxel(idx);
        if ((label < 0 && l != 0) || (label >= 0 && l == label))
        {
          voxel = Vector3i(x, y, z);
          found = l;
          return true;
        }
      }
  return false;
}

} // namespace

int LabelPickingTest(int argc, char *argv[])
{
  if (argc < 3)
  {
    std::cerr << "Usage: " << argv[0] << " LabelPickingTest <testdata_dir> <temp_dir>" << std::endl;
    return EXIT_FAILURE;
  }

  std::string datadir = argv[1];
  std::string tmpdir = std::string(argv[2]) + "/LabelPickingTest";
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
    LabelPickingModel      *picker = gui->GetLabelPickingModel();
    IRISWarningList         wl;

    // Count the events that tell the user interface about a pick
    int n_events = 0;
    auto counter = itk::CStyleCommand::New();
    counter->SetCallback([](itk::Object *, const itk::EventObject &, void *n) { (*static_cast<int *>(n))++; });
    counter->SetClientData(&n_events);
    picker->AddObserver(LabelPickedEvent(), counter);

    driver->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), MAIN_ROLE, wl);
    driver->OpenImage((datadir + "/MRIcrop-seg.gipl.gz").c_str(), LABEL_ROLE, wl);
    LabelImageWrapper *seg = driver->GetSelectedSegmentationLayer();

    Vector3i v_label, v_bg;
    LabelType label = 0, zero = 0;
    check(FindVoxel(seg, -1, v_label, label) && FindVoxel(seg, 0, v_bg, zero),
          "found a voxel with label " + std::to_string(label) + " and one on background");

    std::cout << "Active label" << std::endl;
    picker->PickActiveLabel(v_label);
    check(gs->GetDrawingColorLabel() == label &&
            picker->GetLastPickResult() == LabelPickingModel::PICKED_ACTIVE_LABEL,
          "picking a labeled voxel makes its label active");
    picker->PickActiveLabel(v_bg);
    check(gs->GetDrawingColorLabel() == 0, "picking background makes the clear label active");
    check(n_events == 2, "each pick fires an event");

    std::cout << "Paint over" << std::endl;
    check(gs->GetDrawOverFilter() == DrawOverFilter(PAINT_OVER_ALL, 0), "we start with all labels");
    picker->PickPaintOver(v_label);
    check(gs->GetDrawOverFilter() == DrawOverFilter(PAINT_OVER_ONE, label),
          "picking a labeled voxel paints over its label");

    // On background, we go back to the mode used last, all labels, and then
    // go through the others
    DrawOverFilter expected[] = { DrawOverFilter(PAINT_OVER_ALL, 0), DrawOverFilter(PAINT_OVER_VISIBLE, 0),
                                  DrawOverFilter(PAINT_OVER_ONE, 0), DrawOverFilter(PAINT_OVER_ALL, 0) };
    for (auto &e : expected)
    {
      picker->PickPaintOver(v_bg);
      check(gs->GetDrawOverFilter() == e && picker->GetLastPickedDrawOverFilter() == e,
            "picking background gives " + str(gs->GetDrawOverFilter()) + " (expected " + str(e) + ")");
    }

    // The mode used last is remembered when it is set in the label panel too
    gs->SetDrawOverFilter(DrawOverFilter(PAINT_OVER_VISIBLE, 0));
    picker->PickPaintOver(v_label);
    picker->PickPaintOver(v_bg);
    check(gs->GetDrawOverFilter() == DrawOverFilter(PAINT_OVER_VISIBLE, 0),
          "after picking a label, background goes back to the mode set in the panel (" +
            str(gs->GetDrawOverFilter()) + ")");

    std::cout << "No label painted over itself" << std::endl;
    gs->SetDrawingColorLabel(label);
    gs->SetDrawOverFilter(DrawOverFilter(PAINT_OVER_ONE, 0));
    picker->PickActiveLabel(v_bg);
    check(gs->GetDrawingColorLabel() == 0 && gs->GetDrawOverFilter() == DrawOverFilter(PAINT_OVER_ALL, 0) &&
            picker->GetLastPickChangedOtherLabel(),
          "picking clear over clear paints over all labels instead (" + str(gs->GetDrawOverFilter()) + ")");

    gs->SetDrawOverFilter(DrawOverFilter(PAINT_OVER_VISIBLE, 0));
    gs->SetDrawOverFilter(DrawOverFilter(PAINT_OVER_ONE, label));
    picker->PickActiveLabel(v_label);
    check(gs->GetDrawingColorLabel() == label &&
            gs->GetDrawOverFilter() == DrawOverFilter(PAINT_OVER_VISIBLE, 0) &&
            picker->GetLastPickChangedOtherLabel(),
          "picking a label over itself paints over the mode used last instead (" +
            str(gs->GetDrawOverFilter()) + ")");

    picker->PickPaintOver(v_label);
    check(gs->GetDrawOverFilter() == DrawOverFilter(PAINT_OVER_ONE, label) && gs->GetDrawingColorLabel() == 0 &&
            picker->GetLastPickChangedOtherLabel(),
          "painting over the active label makes the clear label active");

    picker->PickPaintOver(v_bg);
    picker->PickPaintOver(v_bg);
    check(gs->GetDrawOverFilter() == DrawOverFilter(PAINT_OVER_ONE, 0) && gs->GetDrawingColorLabel() == label &&
            picker->GetLastPickChangedOtherLabel(),
          "painting over clear with clear active makes the last active label active (" +
            std::to_string(gs->GetDrawingColorLabel()) + ")");

    picker->PickPaintOver(v_bg);
    check(!picker->GetLastPickChangedOtherLabel(), "otherwise, the other label is left alone");
    gs->SetDrawOverFilter(DrawOverFilter(PAINT_OVER_VISIBLE, 0));

    std::cout << "Undefined label" << std::endl;
    driver->GetColorLabelTable()->SetColorLabelValid(label, false);
    gs->SetDrawingColorLabel(0);
    picker->PickActiveLabel(v_label);
    check(gs->GetDrawingColorLabel() == 0 &&
            picker->GetLastPickResult() == LabelPickingModel::PICKED_UNDEFINED_LABEL &&
            picker->GetLastPickedLabel() == label,
          "a label that is not in the label table is not made active");
    picker->PickPaintOver(v_label);
    check(gs->GetDrawOverFilter() == DrawOverFilter(PAINT_OVER_VISIBLE, 0) &&
            picker->GetLastPickResult() == LabelPickingModel::PICKED_UNDEFINED_LABEL,
          "nor is it painted over");
    driver->GetColorLabelTable()->SetColorLabelValid(label, true);

    std::cout << "Free rotation" << std::endl;
    RegistrationModel *reg = gui->GetRegistrationModel();
    reg->SetFreeRotationMode(true);
    reg->Update();
    driver->SetCursorPosition(Vector3i(39, 55, 32));
    reg->SetCenterOfRotationToCursor();
    reg->ApplyRotation(Vector3d(1.0, 0.0, 0.0), 0.5 * vnl_math::pi);
    reg->Update();

    // Go through a grid of voxels, and compare the picked label with the
    // label under the cursor and with the unrotated label
    CursorInspectionModel *cim = gui->GetCursorInspectionModel();
    Vector3ui size = seg->GetSize();
    int n_voxels = 0, n_same_as_cursor = 0, n_rotated = 0;
    for (unsigned int z = 4; z < size[2]; z += 8)
      for (unsigned int y = 4; y < size[1]; y += 8)
        for (unsigned int x = 4; x < size[0]; x += 8)
        {
          Vector3i v(x, y, z);
          driver->SetCursorPosition(v);
          LabelType at_cursor = cim->GetLabelUnderTheCursorIdModel()->GetValue();
          LabelType picked = picker->GetLabelAtVoxel(v);
          itk::Index<3> idx = {{ x, y, z }};
          n_voxels++;
          n_same_as_cursor += (picked == at_cursor);
          n_rotated += (picked != seg->GetVoxel(idx));
        }
    check(n_same_as_cursor == n_voxels, "the picked label is the label under the cursor at " +
                                          std::to_string(n_same_as_cursor) + " of " +
                                          std::to_string(n_voxels) + " voxels");
    check(n_rotated > 0, "and it differs from the unrotated label at " + std::to_string(n_rotated) +
                           " of them");
    reg->SetFreeRotationMode(false);
    reg->Update();

    std::cout << "New main image" << std::endl;
    check(picker->GetBackgroundDrawOverFilter() == DrawOverFilter(PAINT_OVER_VISIBLE, 0),
          "before, the mode used last is all visible labels");
    driver->OpenImage((datadir + "/t1_chunk.nii.gz").c_str(), MAIN_ROLE, wl);
    check(picker->GetBackgroundDrawOverFilter() == DrawOverFilter(PAINT_OVER_ALL, 0),
          "the mode used last is back to all labels (" + str(picker->GetBackgroundDrawOverFilter()) + ")");

    std::cout << "No labels" << std::endl;
    driver->GetColorLabelTable()->RemoveAllLabels();
    gs->SetDrawingColorLabel(0);
    gs->SetDrawOverFilter(DrawOverFilter(PAINT_OVER_VISIBLE, 0));
    picker->PickPaintOver(v_bg);
    check(gs->GetDrawOverFilter() == DrawOverFilter(PAINT_OVER_ALL, 0) && gs->GetDrawingColorLabel() == 0,
          "with no label to paint with, clear label is skipped (" + str(gs->GetDrawOverFilter()) + ")");
  }
  catch (std::exception &exc)
  {
    std::cerr << "Exception: " << exc.what() << std::endl;
    return EXIT_FAILURE;
  }

  std::cout << (n_failures ? "FAILED: " + std::to_string(n_failures) + " check(s)" : "PASSED") << std::endl;
  return n_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
