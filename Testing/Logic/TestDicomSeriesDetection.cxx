/**
 * TestDicomSeriesDetection.cxx
 *
 * Loading one series from a directory that holds several DICOM series (#218).
 * A CT exam from GE or Siemens used to be treated as a 4D CTA series as a
 * whole, based on the first file, so the series could not be chosen and the
 * first one was always loaded. Now every file in the directory is guessed as
 * a DICOM series directory, and only a series with several images at each
 * position is read as 4D CTA.
 *
 * The first file of series 3 writes SliceThickness as "2.000000" and the
 * others as "2.0" (#128). This used to split the series in two; now the parts
 * are merged, and the ID of the smaller part still loads the whole series, as
 * a workspace saved before the fix may refer to it.
 *
 * The first file of series 4 writes GantryDetectorTilt as "0.000000" and the
 * others as "0.0" (#128). gdcm::IPPSorter refused the first frame because of
 * this, so the frame was left in the opposite slice order: it loaded upside
 * down, and the whole 4D image was shifted along Z.
 *
 * The test exam (Testing/TestData/dicom_ct_exam, see make_dicom_ct_exam.py)
 * has two 3D series and one 4D CTA series. Voxel intensity encodes the series,
 * slice and frame, so reading the wrong series, slice or frame order shows up.
 *
 * A 4D CTA series with a tilted slice plane (dicom_cta_oblique) must not load
 * mirrored (#336).
 *
 * Usage: TestDicomSeriesDetection <testdata_dir>
 */

#include "GuidedNativeImageIO.h"
#include "ImageIODelegates.h"
#include "IRISException.h"
#include "Registry.h"

#include "itkVectorImage.h"
#include "itksys/Directory.hxx"

#include <cmath>
#include <vnl/vnl_math.h>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace
{

static int g_Failures = 0;

#define CHECK(cond, msg)                                                       \
  if (!(cond))                                                                 \
  {                                                                            \
    std::cerr << "FAILED: " << msg << std::endl;                               \
    ++g_Failures;                                                              \
  }

// The series in the test exam
struct SeriesSpec
{
  const char *desc;
  unsigned int n_slices, n_frames;
  bool         is_4dcta;
  const char  *dimensions;
  int          base; // intensity is base + 100 * frame + slice
};

static const SeriesSpec g_Series[] = { { "Axial 3D A", 8, 1, false, "16 x 16 x 8", 1000 },
                                       { "Axial 3D B", 6, 1, false, "16 x 16 x 6", 2000 },
                                       { "Dynamic CTA", 5, 3, true, "16 x 16 x 5 x 3", 0 } };

static void
TestGuessFormat(const std::string &dir)
{
  itksys::Directory d;
  d.Load(dir);
  int n_files = 0;
  for (unsigned long i = 0; i < d.GetNumberOfFiles(); i++)
  {
    std::string fn = d.GetFile(i);
    if (fn.size() < 4 || fn.substr(fn.size() - 4) != ".dcm")
      continue;
    n_files++;
    auto fmt = GuidedNativeImageIO::GuessFormatForFileName(dir + "/" + fn, true);
    CHECK(fmt == GuidedNativeImageIO::FORMAT_DICOM_DIR,
          fn << " guessed as format " << fmt << ", expected DICOM series directory");
  }
  CHECK(n_files == 29, "found " << n_files << " DICOM files, expected 29");
}

// Find the series ID for a description in the parse result
static std::string
FindSeries(const GuidedNativeImageIO::DicomDirectoryParseResult &pr, const std::string &desc)
{
  for (auto &it : pr.SeriesMap)
  {
    Registry r = it.second.MetaData;
    std::string d = r["SeriesDescription"][""];
    if (d.substr(0, desc.size()) == desc)
      return it.first;
  }
  return std::string();
}

static void
TestParse(const std::string &dir)
{
  GuidedNativeImageIO::Pointer io = GuidedNativeImageIO::New();
  io->ParseDicomDirectory(dir);
  auto pr = io->GetLastDicomParseResult();
  CHECK(pr.SeriesMap.size() == 3, "found " << pr.SeriesMap.size() << " series, expected 3");

  for (auto &s : g_Series)
  {
    std::string id = FindSeries(pr, s.desc);
    CHECK(id.size(), "series '" << s.desc << "' not found");
    if (id.empty())
      continue;

    Registry r = pr.SeriesMap[id].MetaData;
    bool     is4d = r["Is4DCTA"][false];
    int      n_images = r["NumberOfImages"][0];
    CHECK(is4d == s.is_4dcta, "series '" << s.desc << "': Is4DCTA = " << is4d);
    CHECK(n_images == (int)(s.n_slices * s.n_frames),
          "series '" << s.desc << "': " << n_images << " images");
    CHECK(r["Dimensions"][""] == std::string(s.dimensions),
          "series '" << s.desc << "': dimensions '" << r["Dimensions"][""] << "', expected '"
                     << s.dimensions << "'");
  }
}

// The ID of the part of series 3 that has a different SliceThickness string
static std::string
FindSeriesAlias(const GuidedNativeImageIO::DicomDirectoryParseResult &pr)
{
  CHECK(pr.SeriesAliases.size() == 1,
        "found " << pr.SeriesAliases.size() << " series aliases, expected 1");
  if (pr.SeriesAliases.size() != 1)
    return std::string();

  auto it = pr.SeriesAliases.begin();
  CHECK(it->second == FindSeries(pr, "Axial 3D B"),
        "series alias " << it->first << " maps to " << it->second << ", expected 'Axial 3D B'");
  return it->first;
}

// Load each series, starting from a file of another series, as the GUI does
// when a file is dropped and then a series is picked from the list. Series 3
// is loaded both by its ID and by the alias
static void
TestLoad(const std::string &dir)
{
  GuidedNativeImageIO::Pointer parser = GuidedNativeImageIO::New();
  parser->ParseDicomDirectory(dir);
  auto pr = parser->GetLastDicomParseResult();

  std::vector<std::pair<std::string, const SeriesSpec *>> to_load;
  for (auto &s : g_Series)
  {
    std::string id = FindSeries(pr, s.desc);
    if (id.size())
      to_load.push_back(std::make_pair(id, &s));
  }
  std::string alias = FindSeriesAlias(pr);
  if (alias.size())
    to_load.push_back(std::make_pair(alias, &g_Series[1]));

  for (auto &item : to_load)
  {
    std::string       id = item.first;
    const SeriesSpec &s = *item.second;
    std::string       tag = std::string("[") + s.desc + (id == alias ? " by alias" : "") + "] ";
    Registry    hints;
    hints["DICOM.SeriesId"] << id;

    GuidedNativeImageIO::Pointer io = GuidedNativeImageIO::New();
    try
    {
      io->ReadNativeImage((dir + "/s2_0001.dcm").c_str(), hints);
    }
    catch (std::exception &exc)
    {
      CHECK(false, tag << "exception while loading: " << exc.what());
      continue;
    }

    auto *native = io->GetNativeImage();
    auto  size = native->GetBufferedRegion().GetSize();
    CHECK(size[0] == 16 && size[1] == 16 && size[2] == s.n_slices && size[3] == s.n_frames,
          tag << "size " << size << ", expected 16 x 16 x " << s.n_slices << " x " << s.n_frames);

    using NativeType = itk::VectorImage<short, 4>;
    auto *nimg = dynamic_cast<NativeType *>(native);
    CHECK(nimg, tag << "native image has unexpected pixel type "
                    << io->GetComponentTypeAsStringInNativeImage());
    if (!nimg || size[2] != s.n_slices || size[3] != s.n_frames)
      continue;

    // The slice number is taken from the position (2mm apart), since the 4D
    // CTA reader stores the slices in the opposite order, with a flipped axis
    int n_bad = 0;
    for (unsigned int t = 0; t < s.n_frames; t++)
      for (unsigned int z = 0; z < s.n_slices; z++)
      {
        NativeType::IndexType idx = { { 8, 8, (long)z, (long)t } };
        NativeType::PointType pt;
        nimg->TransformIndexToPhysicalPoint(idx, pt);
        int expected = s.base + 100 * t + (int)std::lround(pt[2] / 2.0);
        int actual = nimg->GetPixel(idx)[0];
        if (actual != expected)
        {
          if (n_bad++ == 0)
            std::cerr << tag << "slice " << z << " frame " << t << ": " << actual << ", expected "
                      << expected << std::endl;
        }
      }
    CHECK(n_bad == 0, tag << n_bad << " slices have the wrong intensity");
  }
}

// A series whose slice positions hold different numbers of images (#202):
// 8 positions, one of which has a second image. It used to fail with "vector
// too long"; it is now read as one image per position, in file name order,
// with a warning (see make_dicom_uneven_series.py)
static void
TestUnevenSeries(const std::string &dir)
{
  std::string tag = "[uneven series] ";
  GuidedNativeImageIO::Pointer io = GuidedNativeImageIO::New();
  Registry                     hints;
  try
  {
    io->ReadNativeImageHeader((dir + "/m_0001.dcm").c_str(), hints);
  }
  catch (std::exception &exc)
  {
    CHECK(false, tag << "exception while reading the header: " << exc.what());
    return;
  }

  CHECK(io->IsDICOMNonUniformImagesPerPosition(), tag << "not reported as uneven");
  CHECK(io->GetDICOMNumberOfImages() == 9 && io->GetDICOMNumberOfPositions() == 8,
        tag << io->GetDICOMNumberOfImages() << " images at " << io->GetDICOMNumberOfPositions()
            << " positions, expected 9 at 8");

  // Loading it as an image warns about it
  IRISWarningList wl;
  SmartPtr<LoadMainImageDelegate> del = LoadMainImageDelegate::New();
  del->LoadAnatomicImageDelegate::ValidateHeader(io, wl);
  bool warned = false;
  for (auto &w : wl)
    warned |= std::string(w.what()).find("Uneven DICOM Series") != std::string::npos;
  CHECK(warned, tag << "no warning about the uneven series");

  try
  {
    io->ReadNativeImageData();
  }
  catch (std::exception &exc)
  {
    CHECK(false, tag << "exception while loading: " << exc.what());
    return;
  }

  // All nine images, stacked in file name order
  auto *native = io->GetNativeImage();
  auto  size = native->GetBufferedRegion().GetSize();
  CHECK(size[0] == 16 && size[1] == 16 && size[2] == 9 && size[3] == 1,
        tag << "size " << size << ", expected 16 x 16 x 9 x 1");

  // A series with the same number of images everywhere is not uneven
  GuidedNativeImageIO::Pointer io_ct = GuidedNativeImageIO::New();
  Registry                     hints_ct;
  io_ct->ReadNativeImageHeader((dir + "/../dicom_ct_exam/s2_0001.dcm").c_str(), hints_ct);
  CHECK(!io_ct->IsDICOMNonUniformImagesPerPosition(), "[Axial 3D A] reported as uneven");
}

// A 4D CTA series whose slice plane is tilted by 20 degrees (#336). The reader
// flipped the slice axis only when it was exactly (0,0,1), so this series
// loaded mirrored along the slices (see make_dicom_cta_oblique.py)
static void
TestObliqueCTA(const std::string &dir)
{
  std::string tag = "[oblique CTA] ";
  GuidedNativeImageIO::Pointer io = GuidedNativeImageIO::New();
  Registry                     hints;
  try
  {
    io->ReadNativeImage((dir + "/c_0001.dcm").c_str(), hints);
  }
  catch (std::exception &exc)
  {
    CHECK(false, tag << "exception while loading: " << exc.what());
    return;
  }

  using NativeType = itk::VectorImage<short, 4>;
  auto *nimg = dynamic_cast<NativeType *>(io->GetNativeImage());
  CHECK(nimg, tag << "native image has unexpected pixel type");
  if (!nimg)
    return;
  auto size = nimg->GetBufferedRegion().GetSize();
  CHECK(size[2] == 5 && size[3] == 3, tag << "size " << size << ", expected 16 x 16 x 5 x 3");
  if (size[2] != 5 || size[3] != 3)
    return;

  // Slice k is 2k mm along the normal of the slice plane
  double a = 20.0 * vnl_math::pi / 180.0;
  double normal[3] = { 0.0, -std::sin(a), std::cos(a) };
  int    n_bad = 0;
  for (unsigned int t = 0; t < 3; t++)
    for (unsigned int z = 0; z < 5; z++)
    {
      NativeType::IndexType idx = { { 0, 0, (long)z, (long)t } };
      NativeType::PointType pt;
      nimg->TransformIndexToPhysicalPoint(idx, pt);
      double d = pt[0] * normal[0] + pt[1] * normal[1] + pt[2] * normal[2];
      int    expected = 100 * t + (int)std::lround(d / 2.0);
      int    actual = nimg->GetPixel(idx)[0];
      if (actual != expected && n_bad++ == 0)
        std::cerr << tag << "slice " << z << " frame " << t << ": " << actual << ", expected "
                  << expected << std::endl;
    }
  CHECK(n_bad == 0, tag << n_bad << " slices have the wrong intensity");
}

} // namespace

int
TestDicomSeriesDetection(int argc, char *argv[])
{
  if (argc < 2)
  {
    std::cerr << "Usage: " << argv[0] << " TestDicomSeriesDetection <testdata_dir>" << std::endl;
    return 1;
  }

  std::string dir = std::string(argv[1]) + "/dicom_ct_exam";

  TestGuessFormat(dir);
  TestParse(dir);
  TestLoad(dir);
  TestUnevenSeries(std::string(argv[1]) + "/dicom_uneven_series");
  TestObliqueCTA(std::string(argv[1]) + "/dicom_cta_oblique");

  if (g_Failures)
  {
    std::cerr << g_Failures << " check(s) failed" << std::endl;
    return 1;
  }
  std::cout << "All checks passed" << std::endl;
  return 0;
}
