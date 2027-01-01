// Test: exporting a workspace (issue #323). The images and meshes of the open
// workspace are copied to the folder of the exported workspace file, or to a
// subfolder of it, and the exported workspace opens from the copies alone.
//
//   1. Export keeping the names, next to the workspace file. Images in a
//      single file keep their format, the others are saved as NIFTI. Files
//      keep their names, except the ones whose names are not unique
//   2. Anonymous export into a subfolder: scrambled names, all images NIFTI
//      and the mesh saved again as binary VTK
//   3. The workspace that is open is not changed by the export
//   4. With the original files deleted, both exports open with the same
//      layers, labels and mesh
//
// Usage: TestExportWorkspace <testdata_dir> <temp_dir>
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "ImageIODelegates.h"
#include "LabelImageWrapper.h"
#include "UIReporterDelegates.h"
#include "IRISImageData.h"
#include "ImageMeshLayers.h"
#include "GuidedMeshIO.h"
#include <itksys/Directory.hxx>
#include <itkImageFileReader.h>
#include <itkImageFileWriter.h>
#include "IRISException.h"
#include <itksys/SystemTools.hxx>
#include <iostream>
#include <fstream>
#include <algorithm>
#include <string>
#include <vector>

namespace
{

using itksys::SystemTools;

class SimpleSystemInfoDelegate : public SystemInfoDelegate
{
public:
  SimpleSystemInfoDelegate(const char *argv0, std::string tmp)
    : m_Exe(argv0), m_Temp(tmp) {}
  std::string GetApplicationDirectory() override
    { return SystemTools::GetFilenamePath(m_Exe); }
  std::string GetApplicationFile() override { return m_Exe; }
  std::string GetApplicationPermanentDataLocation() override { return ".itksnap_test"; }
  std::string GetUserDocumentsLocation() override { return ".itksnap_test"; }
  std::string GetTempDirectory() override { return m_Temp; }
  std::string EncodeServerURL(const std::string &url) override { return url; }
  void LoadResourceAsImage2D(std::string, GrayscaleImage *) override {}
  void LoadResourceAsRegistry(std::string, Registry &) override {}
  void WriteRGBAImage2D(std::string, RGBAImageType *) override {}
private:
  std::string m_Exe, m_Temp;
};

class SimpleColorMapSource : public AbstractColorMapPresetNameSource
{
public:
  std::string GetPresetName(ColorMap::SystemPreset p, bool) override
    { return "Preset " + std::to_string(static_cast<int>(p)); }
};

static int n_failures = 0;

static void Check(bool cond, const std::string &what)
{
  std::cout << (cond ? "  ok:   " : "  FAIL: ") << what << std::endl;
  if(!cond)
    n_failures++;
}

static void CheckEqual(const std::string &got, const std::string &expected, const std::string &what)
{
  Check(got == expected, what + " -> \"" + got + "\"" +
        (got == expected ? "" : " (expected \"" + expected + "\")"));
}

static void CopyFile(const std::string &src, const std::string &dst)
{
  SystemTools::MakeDirectory(SystemTools::GetFilenamePath(dst));
  if(!SystemTools::CopyFileAlways(src, dst))
    throw IRISException("Cannot copy %s to %s", src.c_str(), dst.c_str());
}

static unsigned long CountLabelVoxels(IRISApplication *app)
{
  unsigned long n = 0;
  LabelImageWrapper::ImageType *img = app->GetSelectedSegmentationLayer()->GetModifiableImage();
  itk::ImageRegionConstIterator<LabelImageWrapper::ImageType> it(img, img->GetBufferedRegion());
  for(; !it.IsAtEnd(); ++it)
    if(it.Get())
      n++;
  return n;
}

// Names of the files in a directory (not of its subdirectories), sorted
static std::vector<std::string> FilesIn(const std::string &dir)
{
  std::vector<std::string> files;
  itksys::Directory d;
  d.Load(dir);
  for(unsigned long i = 0; i < d.GetNumberOfFiles(); i++)
    if(!SystemTools::FileIsDirectory(dir + "/" + d.GetFile(i)))
      files.push_back(d.GetFile(i));
  std::sort(files.begin(), files.end());
  return files;
}

static std::string Join(const std::vector<std::string> &v)
{
  std::string s;
  for(const auto &x : v)
    s += (s.empty() ? "" : ", ") + x;
  return s;
}

// Open an exported workspace and check that everything in it comes from dir
static void CheckExport(const std::string &ws_file, const std::string &dir,
                        unsigned long n_label_voxels)
{
  auto app = IRISApplication::New();
  IRISWarningList wl;
  app->OpenWorkspace(ws_file, wl);

  // Five image layers and one mesh
  std::vector<std::string> files = app->GetLocalFilesInProject();
  Check(files.size() == 6, std::to_string(files.size()) + " files in the workspace");
  for(const auto &f : files)
    Check(SystemTools::GetFilenamePath(f) == dir && SystemTools::FileExists(f),
          "file is in the export folder: " + f);
  Check(CountLabelVoxels(app) == n_label_voxels, "segmentation has the same labels");
  Check(app->GetIRISImageData()->GetMeshLayers()->size() == 1, "one mesh layer");
}

} // namespace

int TestExportWorkspace(int argc, char *argv[])
{
  if(argc < 3)
    {
    std::cerr << "Usage: " << argv[0] << " TestExportWorkspace <testdata_dir> <temp_dir>" << std::endl;
    return 1;
    }

  std::string data_dir = argv[1];
  std::string temp_dir = SystemTools::CollapseFullPath(std::string(argv[2]) + "/TestExportWorkspace");
  SystemTools::RemoveADirectory(temp_dir);
  SystemTools::MakeDirectory(temp_dir);
  SimpleSystemInfoDelegate sidel(argv[0], argv[2]);
  SystemInterface::SetSystemInfoDelegate(&sidel);
  SimpleColorMapSource cmSource;
  ColorMap::SetColorMapPresetNameSource(&cmSource);

  // The files of the workspace are spread over three folders, and all have
  // "patientA" in the name, which a scrambled export must not keep. Two of the
  // overlays have the same file name (but for the case)
  std::string src = temp_dir + "/src", keep = temp_dir + "/keep", anon = temp_dir + "/anon";
  std::string fn_same1 = src + "/b/patientA_pd.gipl.gz", fn_same2 = src + "/c/PatientA_PD.gipl.gz";
  std::string fn_main = src + "/a/patientA_t1.gipl.gz", fn_seg = src + "/a/patientA_seg.gipl.gz";
  std::string fn_ovl = src + "/b/patientA_t2.mhd", fn_mesh = src + "/b/patientA_surf.vtk";

  try
    {
    CopyFile(data_dir + "/MRIcrop-orig.gipl.gz", fn_main);
    CopyFile(data_dir + "/MRIcrop-seg.gipl.gz", fn_seg);

    // The overlay is in a format with a separate header file (.mhd and .raw),
    // which cannot be copied as one file
    {
    typedef itk::Image<short, 3> ShortImage;
    SystemTools::MakeDirectory(src + "/b");
    itk::WriteImage(itk::ReadImage<ShortImage>(fn_main), fn_ovl);
    Check(SystemTools::FileExists(src + "/b/patientA_t2.raw"), "overlay has a separate data file");
    }
    CopyFile(data_dir + "/MRIcrop-ventricle-mesh.vtk", fn_mesh);
    CopyFile(data_dir + "/MRIcrop-orig.gipl.gz", fn_same1);
    CopyFile(data_dir + "/MRIcrop-orig.gipl.gz", fn_same2);

    unsigned long n_label_voxels = 0;
    {
    auto app = IRISApplication::New();
    IRISWarningList wl;
    app->OpenImage(fn_main.c_str(), MAIN_ROLE, wl);
    app->OpenImage(fn_seg.c_str(), LABEL_ROLE, wl);
    app->OpenImage(fn_ovl.c_str(), OVERLAY_ROLE, wl);
    app->OpenImage(fn_same1.c_str(), OVERLAY_ROLE, wl);
    app->OpenImage(fn_same2.c_str(), OVERLAY_ROLE, wl);
    std::vector<std::string> mesh_files = { fn_mesh };
    app->GetIRISImageData()->GetMeshLayers()->AddLayerFromFiles(mesh_files, GuidedMeshIO::FORMAT_VTK);
    n_label_voxels = CountLabelVoxels(app);
    Check(n_label_voxels > 0, "segmentation has labels");
    std::vector<std::string> files_before = app->GetLocalFilesInProject();
    Check(files_before.size() == 6, "workspace has five images and a mesh");

    // ── 1. Keeping the names ──────────────────────────────────────────────
    std::cout << "Export keeping the names:" << std::endl;
    app->ExportProject(keep + "/ws.itksnap", false);
    // The workspace stores the layers by role: main, overlays, segmentations
    std::vector<std::string> got = FilesIn(keep);
    std::vector<std::string> expected = {
      "layer_002_patientA_pd.gipl.gz", "layer_003_PatientA_PD.gipl.gz",
      "patientA_seg.gipl.gz", "patientA_surf.vtk", "patientA_t1.gipl.gz", "patientA_t2.nii.gz",
      "ws.itksnap" };
    Check(got == expected, "files: " + Join(got));

    // ── 2. Scrambled names in a subfolder ─────────────────────────────────
    std::cout << "Export with scrambled names into a subfolder:" << std::endl;
    app->ExportProject(anon + "/ws.itksnap", true, "ws_data");
    got = FilesIn(anon);
    Check(got == std::vector<std::string>({ "ws.itksnap" }), "workspace folder: " + Join(got));
    got = FilesIn(anon + "/ws_data");
    Check(got.size() == 6, "subfolder: " + Join(got));
    Check(SystemTools::LowerCase(Join(got)).find("patienta") == std::string::npos,
          "no original names in the subfolder");

    // The mesh is named by its hash (32 hex digits), and is a binary VTK file
    // without the header of the original
    std::string mesh_name = got.size() == 6 ? got[5] : "";
    Check(mesh_name.find("mesh_000_tp001_000_") == 0 && mesh_name.size() == 19 + 32 + 4 &&
          mesh_name.find(".vtk") == mesh_name.size() - 4, "mesh is named by its hash: " + mesh_name);
    {
    std::ifstream orig(fn_mesh), exported(anon + "/ws_data/" + mesh_name);
    std::string version, header_orig, header, type;
    std::getline(orig, version); std::getline(orig, header_orig);
    std::getline(exported, version); std::getline(exported, header); std::getline(exported, type);
    Check(type == "BINARY", "mesh is binary: " + type);
    Check(header != header_orig, "mesh has a new header: " + header);
    }
    for(size_t i = 0; i < 5 && i < got.size(); i++)
      Check(got[i].find(Registry::Key("layer_%03d_", (int) i)) == 0 &&
            got[i].find(".nii.gz") == got[i].size() - 7, "image is NIFTI: " + got[i]);

    // ── 3. The open workspace is not changed ──────────────────────────────
    std::cout << "The open workspace:" << std::endl;
    Check(app->GetLocalFilesInProject() == files_before, "layers still come from the original files");
    Check(app->GetGlobalState()->GetProjectFilename().empty(), "still has no workspace file");
    }

    // ── 4. The exports open without the original files ────────────────────
    SystemTools::RemoveADirectory(src);
    std::cout << "Opening the export that kept the names:" << std::endl;
    CheckExport(keep + "/ws.itksnap", keep, n_label_voxels);
    std::cout << "Opening the export with scrambled names:" << std::endl;
    CheckExport(anon + "/ws.itksnap", anon + "/ws_data", n_label_voxels);
    }
  catch(std::exception &exc)
    {
    std::cerr << "Exception: " << exc.what() << std::endl;
    return 1;
    }

  std::cout << (n_failures ? "FAILED: " : "PASSED: ") << n_failures << " failure(s)" << std::endl;
  return n_failures ? 1 : 0;
}
