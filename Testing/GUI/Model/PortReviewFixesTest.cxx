// Test: bugs found by the FlyWheel web port of ITK-SNAP (#336).
//
// The port (github.com/flywheel-apps/itk-snap-ui-ext) was written by reading
// our source line by line, and its notes list the places where ITK-SNAP does
// something other than what was meant. This test checks the fixes that don't
// need a Qt widget:
//
//   - Reload from File compares every axis of the header (it only looked at
//     the last one), and compares the direction the right way round, so an
//     oblique image can still be reloaded
//   - a mesh layer in a workspace loads every polydata of a time point, not
//     only the first one
//   - Previous Annotation with nothing selected finds the annotation on or
//     before the current slice (it stepped a reverse iterator the wrong way)
//   - the voxel change report has an entry for a label that is new, and for a
//     label that is gone (the first one crashed), with a real percentage
//   - duplicating a label with a short description adds " copy" (it threw)
//   - a 3D brush of even size is as thick along the slice axis as across it
//   - Smooth Labels uses the voxel spacing for a sigma in mm
//   - the label use history replaces its oldest entry, even the first one
//   - a deleted saved object (e.g., a color map preset) is gone for good
//   - VoxBo .cub.gz files can be written and read

#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "GenericSliceModel.h"
#include "SliceWindowCoordinator.h"
#include "LabelImageWrapper.h"
#include "AnnotationModel.h"
#include "ImageAnnotationData.h"
#include "VoxelChangeReportModel.h"
#include "LabelEditorModel.h"
#include "PaintbrushModel.h"
#include "SmoothLabelsModel.h"
#include "LabelUseHistory.h"
#include "ColorLabelTable.h"
#include "StandaloneMeshWrapper.h"
#include "GuidedMeshIO.h"
#include "GlobalState.h"
#include "UIReporterDelegates.h"
#include "ImageIODelegates.h"
#include "IRISException.h"
#include "SystemInterface.h"
#include "ColorMap.h"
#include "itkVoxBoCUBImageIO.h"
#include "itkImageFileReader.h"
#include "itkImageFileWriter.h"
#include "itkImageRegionConstIterator.h"
#include "itksys/SystemTools.hxx"
#include <vtkSphereSource.h>
#include <vtkPolyDataWriter.h>
#include <vtkSmartPointer.h>
#include <algorithm>
#include <cmath>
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

// A viewport of 600 x 400 pixels
class DummyViewportReporter : public ViewportSizeReporter
{
public:
  irisITKObjectMacro(DummyViewportReporter, ViewportSizeReporter)

  bool CanReportSize() override { return true; }
  Vector2ui GetViewportSize() override { return Vector2ui(600, 400); }
  float GetViewportPixelRatio() override { return 1.0f; }
  Vector2ui GetLogicalViewportSize() override { return Vector2ui(600, 400); }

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

using ShortImage = itk::Image<short, 3>;

static ShortImage::Pointer ReadShort(const std::string &fn)
{
  auto reader = itk::ImageFileReader<ShortImage>::New();
  reader->SetFileName(fn);
  reader->Update();
  return reader->GetOutput();
}

static void WriteShort(ShortImage *img, const std::string &fn)
{
  auto writer = itk::ImageFileWriter<ShortImage>::New();
  writer->SetInput(img);
  writer->SetFileName(fn);
  writer->Update();
}

// Number of voxels with the given label in the selected segmentation
static unsigned long CountLabel(IRISApplication *driver, LabelType label)
{
  auto *img = driver->GetSelectedSegmentationLayer()->GetImage();
  unsigned long n = 0;
  itk::ImageRegionConstIterator<LabelImageWrapper::ImageType> it(img, img->GetBufferedRegion());
  for (; !it.IsAtEnd(); ++it)
    if (it.Get() == label)
      n++;
  return n;
}

// Reload from File: every axis counts, and an oblique image can be reloaded
static void TestReloadHeader(GlobalUIModel *gui, const std::string &datadir, const std::string &tmpdir)
{
  std::cout << "Reload from File" << std::endl;
  IRISApplication *driver = gui->GetDriver();
  IRISWarningList  wl;

  // An oblique image, rotated by 30 degrees about z, so that its direction
  // matrix is not symmetric
  ShortImage::Pointer img = ReadShort(datadir + "/MRIcrop-orig.gipl.gz");
  ShortImage::DirectionType dir;
  dir.SetIdentity();
  double a = 30.0 * vnl_math::pi / 180.0;
  dir(0, 0) = std::cos(a); dir(0, 1) = -std::sin(a);
  dir(1, 0) = std::sin(a); dir(1, 1) = std::cos(a);
  img->SetDirection(dir);
  std::string fn = tmpdir + "/oblique.nii.gz";
  WriteShort(img, fn);

  driver->OpenImage(fn.c_str(), MAIN_ROLE, wl);
  auto validate = [&]() {
    SmartPtr<ReloadAnatomicWrapperDelegate> del = ReloadAnatomicWrapperDelegate::New();
    del->Initialize(driver, driver->GetCurrentImageData()->GetMain());
    try
    {
      IRISWarningList wl_reload;
      del->ValidateHeader(wl_reload);
      return true;
    }
    catch (IRISException &)
    {
      return false;
    }
  };
  check(validate(), "the same oblique file can be reloaded");

  // Change the spacing of the first axis only; the check used to look only at
  // the last axis
  auto spacing = img->GetSpacing();
  spacing[0] *= 1.5;
  img->SetSpacing(spacing);
  WriteShort(img, fn);
  check(!validate(), "a file with another spacing along x cannot be reloaded");

  driver->UnloadMainImage();
}

// A mesh layer in a workspace with two polydata at one time point
static void TestMeshPolyData(const std::string &tmpdir)
{
  std::cout << "Mesh layer polydata" << std::endl;
  Registry folder;
  Registry &tp = folder.Folder("MeshTimePoints").Folder(Registry::Key("TimePoint[%03d]", 1));
  for (int i = 0; i < 2; i++)
  {
    auto sphere = vtkSmartPointer<vtkSphereSource>::New();
    sphere->SetCenter(10.0 * i, 0.0, 0.0);
    auto writer = vtkSmartPointer<vtkPolyDataWriter>::New();
    std::string fn = tmpdir + "/sphere" + std::to_string(i) + ".vtk";
    writer->SetInputConnection(sphere->GetOutputPort());
    writer->SetFileName(fn.c_str());
    writer->Write();

    Registry &poly = tp.Folder(Registry::Key("PolyData[%03d]", i));
    poly["AbsolutePath"] << fn;
    GuidedMeshIO::SetFileFormat(poly, GuidedMeshIO::FORMAT_VTK);
  }

  SmartPtr<StandaloneMeshWrapper> mesh = StandaloneMeshWrapper::New();
  std::string dir = tmpdir;
  mesh->LoadFromRegistry(folder, dir, dir, 1, RemoteIOContext());
  MeshAssembly *assembly = mesh->GetMeshAssembly(0);
  check(assembly && assembly->size() == 2,
        "both polydata of the time point are loaded (" +
          std::to_string(assembly ? assembly->size() : 0) + ")");
}

// Previous Annotation with no annotation selected, in each view
static void TestPreviousAnnotation(GlobalUIModel *gui)
{
  std::cout << "Previous annotation" << std::endl;
  IRISApplication *driver = gui->GetDriver();
  Vector3i cursor = driver->GetCursorPosition();
  for (unsigned int view = 0; view < 3; view++)
  {
    GenericSliceModel *sm = gui->GetSliceModel(view);
    AnnotationModel *am = gui->GetAnnotationModel(view);
    ImageAnnotationData *adata = driver->GetCurrentImageData()->GetAnnotations();
    adata->Reset();

    // One landmark before the current slice and one after it
    unsigned int axis = sm->GetSliceDirectionInImageSpace();
    SmartPtr<annot::LandmarkAnnotation> before, after;
    for (int k : {-3, 3})
    {
      SmartPtr<annot::LandmarkAnnotation> lm = annot::LandmarkAnnotation::New();
      annot::Landmark l;
      l.Text = k < 0 ? "before" : "after";
      l.Pos = to_double(cursor);
      l.Pos[axis] += k;
      l.Offset = Vector2d(0.0);
      lm->SetLandmark(l);
      lm->SetPlane(axis);
      lm->SetSelected(false);
      adata->AddAnnotation(lm);
      (k < 0 ? before : after) = lm;
    }

    // Previous goes to the first annotation on or before the current slice
    // (slice numbers are image indices). The annotations are sorted in display
    // order, so in some views the search has to step past the other one first,
    // which is where it went wrong
    am->GoToPreviousAnnotation();
    check(before->GetSelected() && !after->GetSelected(),
          "view " + std::to_string(view) + ": the landmark on an earlier slice is selected");
    adata->Reset();
    driver->SetCursorPosition(cursor);
  }
}

// The voxel change report, with a label that is new and one that is gone
static void TestVoxelChangeReport(GlobalUIModel *gui)
{
  std::cout << "Voxel change report" << std::endl;
  IRISApplication        *driver = gui->GetDriver();
  VoxelChangeReportModel *report = gui->GetVoxelChangeReportModel();

  // Find two labels in the segmentation
  std::vector<LabelType> labels;
  for (LabelType l = 1; l < 10 && labels.size() < 2; l++)
    if (CountLabel(driver, l) > 0)
      labels.push_back(l);
  check(labels.size() == 2, "the segmentation has two labels");
  if (labels.size() < 2)
    return;

  // Turn the first label into label 200, which was not there, and clear the
  // second one
  unsigned long n_first = CountLabel(driver, labels[0]);
  report->setStartingPoint();
  driver->ReplaceLabel(200, labels[0]);
  driver->ReplaceLabel(0, labels[1]);

  auto &rep = report->getReport();
  auto  fit = rep.find(driver->GetSelectedSegmentationLayer()->GetTimePointIndex());
  check(fit != rep.end(), "the report has the current time point");
  if (fit == rep.end())
    return;

  auto *added = fit->second.count(200) ? fit->second[200] : nullptr;
  check(added && added->cnt_before == 0 && added->cnt_after == n_first,
        "a label that is new has an entry with its voxels");

  auto *gone = fit->second.count(labels[1]) ? fit->second[labels[1]] : nullptr;
  check(gone && gone->cnt_after == 0 && gone->cnt_change < 0 &&
          std::abs(gone->vol_change_pct + 100.0) < 1e-9,
        "a label that is gone changes by -100%");

  driver->Undo();
  driver->Undo();
}

// Duplicating a label whose description is shorter than " copy"
static void TestDuplicateLabel(GlobalUIModel *gui)
{
  std::cout << "Duplicate label" << std::endl;
  LabelEditorModel *editor = gui->GetLabelEditorModel();
  editor->GetCurrentLabelModel()->SetValue(1);
  editor->GetCurrentLabelDescriptionModel()->SetValue("GM");
  bool ok = true;
  try
  {
    editor->MakeNewLabel(true);
  }
  catch (std::exception &)
  {
    ok = false;
  }
  check(ok, "duplicating label \"GM\" does not throw");
  check(ok && editor->GetCurrentLabelDescriptionModel()->GetValue() == "GM copy",
        "the copy is called \"GM copy\"");
}

// A 3D square brush of size 8 paints 8 x 8 x 8 voxels
static void TestBrush3D(GlobalUIModel *gui)
{
  std::cout << "3D brush" << std::endl;
  IRISApplication *driver = gui->GetDriver();
  GlobalState     *gs = driver->GetGlobalState();

  PaintbrushSettings pbs = gs->GetPaintbrushSettings();
  pbs.shape = PAINTBRUSH_RECTANGULAR;
  pbs.smart_mode = PAINTBRUSH_MANUAL;
  pbs.radius = 4.0;
  pbs.volumetric = true;
  pbs.isotropic = false;
  gs->SetPaintbrushSettings(pbs);
  gs->SetDrawingColorLabel(201);
  gs->SetDrawOverFilter(DrawOverFilter(PAINT_OVER_ALL, 0));

  for (unsigned int view = 0; view < 3; view++)
  {
    GenericSliceModel *sm = gui->GetSliceModel(view);
    Vector3i cursor = driver->GetCursorPosition();
    Vector3d xSlice = sm->MapImageToSlice(to_double(cursor) + Vector3d(0.5));
    gui->GetPaintbrushModel(view)->ProcessPushEvent(xSlice, Vector2ui(0, 0), false);
    gui->GetPaintbrushModel(view)->ProcessDragEvent(xSlice, xSlice, 0.0, true);
    unsigned long n = CountLabel(driver, 201);
    check(n == 512, "view " + std::to_string(view) + ": size 8 paints 512 voxels (" +
                      std::to_string(n) + ")");
    driver->Undo();
  }
}

// Smooth Labels: a sigma in mm takes the voxel spacing into account. The
// segmentation has spacing 0.5 x 1 x 2, so 1 voxel is 0.5, 1 and 2 mm
static void TestSmoothLabels(GlobalUIModel *gui, const std::string &datadir, const std::string &tmpdir)
{
  std::cout << "Smooth labels" << std::endl;
  IRISApplication *driver = gui->GetDriver();
  IRISWarningList  wl;

  ShortImage::Pointer main = ReadShort(datadir + "/MRIcrop-orig.gipl.gz");
  ShortImage::Pointer seg = ReadShort(datadir + "/MRIcrop-seg.gipl.gz");
  ShortImage::SpacingType sp;
  sp[0] = 0.5; sp[1] = 1.0; sp[2] = 2.0;
  main->SetSpacing(sp);
  seg->SetSpacing(sp);
  WriteShort(main, tmpdir + "/aniso_main.nii.gz");
  WriteShort(seg, tmpdir + "/aniso_seg.nii.gz");
  driver->OpenImage((tmpdir + "/aniso_main.nii.gz").c_str(), MAIN_ROLE, wl);
  driver->OpenImage((tmpdir + "/aniso_seg.nii.gz").c_str(), LABEL_ROLE, wl);

  std::unordered_set<LabelType> labels;
  for (LabelType l = 1; l < 10; l++)
    if (CountLabel(driver, l) > 0)
      labels.insert(l);

  // Smooth and keep the result, then undo
  auto smooth = [&](std::vector<double> sigma, SmoothLabelsModel::SigmaUnit unit) {
    gui->GetSmoothLabelsModel()->Smooth(labels, sigma, unit, false);
    std::vector<LabelType> result;
    auto *img = driver->GetSelectedSegmentationLayer()->GetImage();
    itk::ImageRegionConstIterator<LabelImageWrapper::ImageType> it(img, img->GetBufferedRegion());
    for (; !it.IsAtEnd(); ++it)
      result.push_back(it.Get());
    driver->Undo();
    return result;
  };

  auto vox = smooth({ 2.0, 2.0, 2.0 }, SmoothLabelsModel::vox);
  auto mm_same = smooth({ 1.0, 2.0, 4.0 }, SmoothLabelsModel::mm);
  auto mm_iso = smooth({ 2.0, 2.0, 2.0 }, SmoothLabelsModel::mm);
  check(vox == mm_same, "2 voxels is the same as 1 x 2 x 4 mm");
  check(vox != mm_iso, "2 voxels is not the same as 2 mm");

  driver->UnloadMainImage();
}

// The label use history replaces the oldest entry, also the very first one
static void TestLabelUseHistory(GlobalUIModel *gui)
{
  std::cout << "Label use history" << std::endl;
  SmartPtr<LabelUseHistory> history = LabelUseHistory::New();
  history->SetColorLabelTable(gui->GetDriver()->GetColorLabelTable());

  // A new history is filled with the first labels of the table, with time
  // stamps 0, 1, 2, ... Using a new pair should replace the first of these,
  // which has time stamp 0 (it replaced the second one)
  check(history->GetSize() == LabelUseHistory::GetMaximumSize(), "the history starts full");
  auto first = history->GetHistoryEntry(0), second = history->GetHistoryEntry(1);
  history->RecordLabelUse(first.first, DrawOverFilter(PAINT_OVER_VISIBLE, 0));

  bool has_first = false, has_second = false;
  for (int i = 0; i < history->GetSize(); i++)
  {
    auto &e = history->GetHistoryEntry(i);
    has_first |= (e == first);
    has_second |= (e == second);
  }
  check(!has_first && has_second, "the first entry is the one replaced");
}

// A deleted saved object does not come back
static void TestDeleteSavedObject(GlobalUIModel *gui)
{
  std::cout << "Deleted saved object" << std::endl;
  SystemInterface *si = gui->GetSystemInterface();
  Registry         reg;
  reg["Test"] << 1;
  si->UpdateSavedObject("ColorMaps", "MyPreset", reg);
  auto names = si->GetSavedObjectNames("ColorMaps");
  check(std::find(names.begin(), names.end(), "MyPreset") != names.end(), "the preset is saved");
  si->DeleteSavedObject("ColorMaps", "MyPreset");
  names = si->GetSavedObjectNames("ColorMaps");
  check(std::find(names.begin(), names.end(), "MyPreset") == names.end(), "the preset is deleted");
}

// VoxBo .cub.gz files can be written and read
static void TestVoxBoGzip(GlobalUIModel *gui, const std::string &datadir, const std::string &tmpdir)
{
  std::cout << "VoxBo .cub.gz" << std::endl;
  ShortImage::Pointer img = ReadShort(datadir + "/MRIcrop-orig.gipl.gz");
  std::string fn = tmpdir + "/mri.cub.gz";
  bool ok = true;
  try
  {
    auto writer = itk::ImageFileWriter<ShortImage>::New();
    writer->SetImageIO(itk::VoxBoCUBImageIO::New());
    writer->SetInput(img);
    writer->SetFileName(fn);
    writer->Update();

    IRISWarningList wl;
    gui->GetDriver()->OpenImage(fn.c_str(), MAIN_ROLE, wl);
  }
  catch (std::exception &exc)
  {
    std::cout << "    " << exc.what() << std::endl;
    ok = false;
  }
  check(ok, "the file is written and opened");
  if (!ok)
    return;

  // Compare the voxels
  ImageWrapperBase *main = gui->GetDriver()->GetCurrentImageData()->GetMain();
  auto size = img->GetBufferedRegion().GetSize();
  int  n_bad = 0;
  for (unsigned int k = 0; k < size[2]; k += 7)
    for (unsigned int j = 0; j < size[1]; j += 7)
      for (unsigned int i = 0; i < size[0]; i += 7)
      {
        vnl_vector<double> v;
        main->SampleIntensityAtReferenceIndex({ { i, j, k } }, 0, false, v);
        if (v[0] != img->GetPixel({ { i, j, k } }))
          n_bad++;
      }
  check(n_bad == 0, "the voxels are the same");
  gui->GetDriver()->UnloadMainImage();
}

} // namespace

int PortReviewFixesTest(int argc, char *argv[])
{
  if (argc < 3)
  {
    std::cerr << "Usage: " << argv[0] << " PortReviewFixesTest <testdata_dir> <temp_dir>" << std::endl;
    return EXIT_FAILURE;
  }

  std::string datadir = argv[1];
  std::string tmpdir = std::string(argv[2]) + "/PortReviewFixesTest";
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

    // The slice views need to know the size of their viewport
    SmartPtr<DummyViewportReporter> reporter = DummyViewportReporter::New();
    for (unsigned int i = 0; i < 3; i++)
      gui->GetSliceModel(i)->SetSizeReporter(reporter);

    TestReloadHeader(gui, datadir, tmpdir);
    TestMeshPolyData(tmpdir);

    driver->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), MAIN_ROLE, wl);
    driver->OpenImage((datadir + "/MRIcrop-seg.gipl.gz").c_str(), LABEL_ROLE, wl);
    for (unsigned int i = 0; i < 3; i++)
      gui->GetSliceModel(i)->Update();
    gui->GetSliceCoordinator()->Update();

    TestPreviousAnnotation(gui);
    TestVoxelChangeReport(gui);
    TestDuplicateLabel(gui);
    TestBrush3D(gui);
    TestLabelUseHistory(gui);
    TestDeleteSavedObject(gui);
    driver->UnloadMainImage();

    TestSmoothLabels(gui, datadir, tmpdir);
    TestVoxBoGzip(gui, datadir, tmpdir);
  }
  catch (std::exception &exc)
  {
    std::cerr << "Exception: " << exc.what() << std::endl;
    return EXIT_FAILURE;
  }

  if (n_failures)
  {
    std::cerr << n_failures << " check(s) failed" << std::endl;
    return EXIT_FAILURE;
  }
  std::cout << "All checks passed" << std::endl;
  return EXIT_SUCCESS;
}
