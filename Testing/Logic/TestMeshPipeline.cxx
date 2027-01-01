// Test: the 3D meshes of a segmentation and of a level set (#333).
//
// The meshes are made with vtkFlyingEdges3D and are left as triangles. They
// are compared here, triangle by triangle, with the meshes that
// vtkMarchingCubes gives for the same label.
//
//   1. No smoothing: the same triangles, and the same normals at the points.
//   2. Gaussian smoothing: the same, when marching cubes is given the 16-bit
//      image of the label that the pipeline smooths. The mesh is also close
//      to that of a float image of the label, which the pipeline used before.
//   3. Decimation and mesh smoothing: triangles only, of a plausible number.
//      Switching these options changes the last filter of the pipeline.
//   4. A level set image (LevelSetMeshPipeline): the same triangles.
//   5. Export to STL, VTK and VTP gives back the same number of triangles.
//
// All of this is done for an oblique image with anisotropic voxels and for
// the same image with one axis flipped, where the faces have to be flipped
// too. If VTK has the STDThread SMP backend, it is done with and without
// threads.
//
// With a third argument, the segmentation in that file is used instead of the
// test segmentation, which is a way to check and time the meshes of a
// segmentation of your own. Only 1 and 2 are done then, since decimation is
// slow for a large segmentation.
//
// Usage: TestMeshPipeline <testdata_dir> <temp_dir> [segmentation]

#include "MultiLabelMeshPipeline.h"
#include "LevelSetMeshPipeline.h"
#include "MeshOptions.h"
#include "GuidedMeshIO.h"
#include "Registry.h"
#include "AllPurposeProgressAccumulator.h"
#include "RLEImageRegionIterator.h"
#include "RLERegionOfInterestImageFilter.h"

#include "itkImageFileReader.h"
#include "itkImageRegionConstIterator.h"
#include "itkImageRegionIteratorWithIndex.h"
#include "itkBinaryThresholdImageFilter.h"
#include "itkImageDuplicator.h"

#include <vtkCellArray.h>
#include <vtkCellArrayIterator.h>
#include <vtkFloatArray.h>
#include <vtkIdList.h>
#include <vtkImageData.h>
#include <vtkImageGaussianSmooth.h>
#include <vtkMarchingCubes.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkPolyDataReader.h>
#include <vtkSMP.h>
#include <vtkSMPTools.h>
#include <vtkSTLReader.h>
#include <vtkStaticPointLocator.h>
#include <vtkXMLPolyDataReader.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace
{

using LabelImage = itk::Image<LabelType, 3>;
using RLELabelImage = MultiLabelMeshPipeline::InputImageType;
using FloatImage = itk::Image<float, 3>;
using ShortImage = itk::Image<short, 3>;

static int n_failures = 0;

static void Check(bool cond, const std::string &what)
{
  if(!cond)
    {
    printf("    FAIL: %s\n", what.c_str());
    n_failures++;
    }
}

/**
 * The reference mesh: marching cubes on a float or 16-bit image, with or
 * without the Gaussian smoothing. Like the image that the mesh pipeline hands
 * to VTK, the reference image has the spacing of the ITK image but neither
 * its origin nor its direction.
 */
template <class TImage>
static vtkSmartPointer<vtkPolyData> ReferenceMesh(TImage *image, double sigma)
{
  using PixelType = typename TImage::PixelType;
  auto size = image->GetBufferedRegion().GetSize();
  auto spacing = image->GetSpacing();

  vtkNew<vtkImageData> vtkimg;
  vtkimg->SetDimensions((int) size[0], (int) size[1], (int) size[2]);
  vtkimg->SetSpacing(spacing[0], spacing[1], spacing[2]);
  vtkimg->AllocateScalars(sizeof(PixelType) == sizeof(float) ? VTK_FLOAT : VTK_SHORT, 1);
  std::memcpy(vtkimg->GetScalarPointer(), image->GetBufferPointer(),
              sizeof(PixelType) * image->GetBufferedRegion().GetNumberOfPixels());

  vtkNew<vtkImageGaussianSmooth> gaussian;
  gaussian->SetInputData(vtkimg);
  gaussian->SetStandardDeviation(sigma, sigma, sigma);
  gaussian->SetRadiusFactors(1.5, 1.5, 1.5);

  vtkNew<vtkMarchingCubes> mc;
  if(sigma > 0)
    mc->SetInputConnection(gaussian->GetOutputPort());
  else
    mc->SetInputData(vtkimg);
  mc->ComputeScalarsOff();
  mc->ComputeGradientsOff();
  mc->ComputeNormalsOn();
  mc->SetValue(0, 0.0);
  mc->Update();
  return mc->GetOutput();
}

using Triangle = std::array<vtkIdType, 3>;

/**
 * The triangles of a mesh, each as a sorted triple of point ids taken through
 * a map, and the list sorted. Triangles that the map collapses are left out.
 * Returns false if the mesh has cells that are not triangles.
 */
static bool GetTriangles(vtkPolyData *mesh, const std::vector<vtkIdType> &point_map,
                         std::vector<Triangle> &triangles)
{
  bool only_triangles = mesh->GetNumberOfVerts() == 0 && mesh->GetNumberOfLines() == 0 &&
                        mesh->GetNumberOfStrips() == 0;
  vtkNew<vtkIdList> ids;
  auto it = vtk::TakeSmartPointer(mesh->GetPolys()->NewIterator());
  for(it->GoToFirstCell(); !it->IsDoneWithTraversal(); it->GoToNextCell())
    {
    it->GetCurrentCell(ids);
    if(ids->GetNumberOfIds() != 3)
      {
      only_triangles = false;
      continue;
      }
    Triangle t = { point_map[ids->GetId(0)], point_map[ids->GetId(1)], point_map[ids->GetId(2)] };
    std::sort(t.begin(), t.end());
    if(t[0] != t[1] && t[1] != t[2])
      triangles.push_back(t);
    }
  std::sort(triangles.begin(), triangles.end());
  return only_triangles;
}

/**
 * Six times the volume enclosed by a mesh, positive if the triangles are
 * ordered counter-clockwise when seen from outside.
 */
static double SignedVolume(vtkPolyData *mesh)
{
  double center[3], volume = 0;
  mesh->GetCenter(center);
  vtkNew<vtkIdList> ids;
  auto it = vtk::TakeSmartPointer(mesh->GetPolys()->NewIterator());
  for(it->GoToFirstCell(); !it->IsDoneWithTraversal(); it->GoToNextCell())
    {
    it->GetCurrentCell(ids);
    double p[3][3];
    for(int j = 0; j < 3; j++)
      {
      mesh->GetPoint(ids->GetId(j), p[j]);
      for(int d = 0; d < 3; d++)
        p[j][d] -= center[d];
      }
    volume += p[0][0] * (p[1][1] * p[2][2] - p[1][2] * p[2][1])
            - p[0][1] * (p[1][0] * p[2][2] - p[1][2] * p[2][0])
            + p[0][2] * (p[1][0] * p[2][1] - p[1][1] * p[2][0]);
    }
  return volume;
}

/**
 * Compare a mesh from the pipeline, which is in the RAS physical space of an
 * image, with a reference mesh of that image. Every point must be within tol
 * (in mm) of a point of the reference. If the meshes should be the same, the
 * points must also have the same normals, the two must have the same
 * triangles, and the triangles must face the same way.
 */
static void CompareWithReference(vtkPolyData *mesh, vtkPolyData *ref,
                                 const itk::ImageBase<3> *geometry, double tol,
                                 const std::string &name, bool same = true)
{
  // Points of the reference that are in the same place count as one point.
  // That happens when the surface passes through the center of a voxel.
  std::vector<vtkIdType> ref_map(ref->GetNumberOfPoints());
  vtkNew<vtkStaticPointLocator> locator;
  if(ref->GetNumberOfPoints() > 0)
    {
    locator->SetDataSet(ref);
    locator->BuildLocator();
    locator->MergePoints(tol, ref_map.data());
    }

  // From RAS to the space of the reference and back, for the normals
  auto spacing = geometry->GetSpacing();
  auto direction = geometry->GetDirection();
  vtkDataArray *normals = mesh->GetPointData()->GetNormals();
  vtkDataArray *ref_normals = ref->GetPointData()->GetNormals();
  Check(normals != nullptr, name + ": the mesh has no normals");

  // Match each point to a point of the reference
  std::vector<vtkIdType> mesh_map(mesh->GetNumberOfPoints());
  double max_dist = 0, max_normal_diff = 0;
  size_t n_far = 0;
  for(vtkIdType i = 0; i < mesh->GetNumberOfPoints() && ref->GetNumberOfPoints() > 0; i++)
    {
    double x[3], y[3];
    mesh->GetPoint(i, x);
    itk::Point<double, 3> lps;
    lps[0] = -x[0]; lps[1] = -x[1]; lps[2] = x[2];
    auto index = geometry->TransformPhysicalPointToContinuousIndex<double>(lps);
    for(int d = 0; d < 3; d++)
      x[d] = index[d] * spacing[d];

    vtkIdType j = locator->FindClosestPoint(x);
    ref->GetPoint(j, y);
    double dist = std::sqrt((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) +
                            (x[2] - y[2]) * (x[2] - y[2]));
    max_dist = std::max(max_dist, dist);
    if(dist > tol)
      n_far++;
    mesh_map[i] = ref_map[j];

    if(normals && ref_normals)
      {
      // The reference normal, rotated to RAS
      double n[3], nr[3];
      normals->GetTuple(i, n);
      ref_normals->GetTuple(j, nr);
      itk::Vector<double, 3> v;
      v[0] = nr[0]; v[1] = nr[1]; v[2] = nr[2];
      v = direction * v;
      v[0] = -v[0]; v[1] = -v[1];
      for(int d = 0; d < 3; d++)
        max_normal_diff = std::max(max_normal_diff, std::abs(n[d] - v[d]));
      }
    }

  std::vector<Triangle> tri, ref_tri;
  bool only_triangles = GetTriangles(mesh, mesh_map, tri);
  GetTriangles(ref, ref_map, ref_tri);

  double vol = SignedVolume(mesh), ref_vol = SignedVolume(ref);

  printf("    %-28s %8d triangles (reference %8d), max distance %.2g mm, "
         "max normal difference %.2g\n",
         name.c_str(), (int) mesh->GetNumberOfPolys(), (int) ref->GetNumberOfPolys(),
         max_dist, max_normal_diff);

  Check(only_triangles, name + ": the mesh has cells that are not triangles");
  Check(n_far == 0, name + ": " + std::to_string(n_far) + " points are not on the reference");
  Check(vol * ref_vol > 0, name + ": the triangles face the other way");
  if(same)
    {
    Check(mesh->GetNumberOfPolys() == ref->GetNumberOfPolys(),
          name + ": the number of triangles differs from the reference");
    Check(mesh->GetNumberOfPoints() == ref->GetNumberOfPoints(),
          name + ": the number of points differs from the reference");
    Check(tri == ref_tri, name + ": the triangles differ from the reference");
    Check(max_normal_diff < 1e-3, name + ": the normals differ from the reference");
    }
}

/** The image of a label, with a value inside the label and minus that value outside */
template <class TImage>
static typename TImage::Pointer ThresholdLabel(LabelImage *image, LabelType label,
                                               typename TImage::PixelType value)
{
  auto threshold = itk::BinaryThresholdImageFilter<LabelImage, TImage>::New();
  threshold->SetInput(image);
  threshold->SetLowerThreshold(label);
  threshold->SetUpperThreshold(label);
  threshold->SetInsideValue(value);
  threshold->SetOutsideValue(-value);
  threshold->Update();
  return threshold->GetOutput();
}

/** Update the meshes of a segmentation with the given options, and time it */
static std::map<LabelType, vtkSmartPointer<vtkPolyData>>
UpdateMeshes(MultiLabelMeshPipeline *pipeline, MeshOptions *options, const char *what)
{
  auto t0 = std::chrono::steady_clock::now();
  pipeline->SetMeshOptions(options);
  pipeline->UpdateMeshes(DoNothingCommandSingleton::GetInstance().GetCommand());
  std::chrono::duration<double, std::milli> ms = std::chrono::steady_clock::now() - t0;
  auto meshes = pipeline->GetMeshCollection();
  size_t n_cells = 0, kb = 0;
  for(auto &it : meshes)
    {
    n_cells += it.second->GetNumberOfPolys() + it.second->GetNumberOfStrips();
    kb += it.second->GetActualMemorySize();
    }
  printf("  %s: %d meshes, %d cells, %.1f MB, %.0f ms\n", what, (int) meshes.size(), (int) n_cells,
         kb / 1024.0, ms.count());
  return meshes;
}

static void TestSegmentation(LabelImage *image, const std::string &temp_dir, bool all_steps)
{
  // The image as the segmentation layer stores it
  auto to_rle = itk::RegionOfInterestImageFilter<LabelImage, RLELabelImage>::New();
  to_rle->SetInput(image);
  to_rle->SetRegionOfInterest(image->GetLargestPossibleRegion());
  to_rle->Update();

  auto pipeline = MultiLabelMeshPipeline::New();
  pipeline->SetImage(to_rle->GetOutput());

  auto options = MeshOptions::New();
  options->SetUseGaussianSmoothing(false);
  options->SetUseDecimation(false);
  options->SetUseMeshSmoothing(false);

  // 1. No smoothing
  auto plain = UpdateMeshes(pipeline, options, "No smoothing");
  Check(!plain.empty(), "the segmentation has no meshes");
  std::map<LabelType, vtkIdType> n_plain;
  for(auto &it : plain)
    {
    auto ref = ReferenceMesh(ThresholdLabel<FloatImage>(image, it.first, 1.0f).GetPointer(), 0.0);
    CompareWithReference(it.second, ref, image, 1e-3, "label " + std::to_string(it.first));
    n_plain[it.first] = it.second->GetNumberOfPolys();
    }

  // 5. Export of these meshes
  if(all_steps)
    {
    vtkPolyData *mesh = plain.begin()->second;
    GuidedMeshIO io;
    for(auto format : { GuidedMeshIO::FORMAT_STL, GuidedMeshIO::FORMAT_VTK, GuidedMeshIO::FORMAT_VTP })
      {
      Registry reg;
      io.SetFileFormat(reg, format);
      std::string fn = temp_dir + "/TestMeshPipeline_export" +
                       (format == GuidedMeshIO::FORMAT_STL ? ".stl" :
                        format == GuidedMeshIO::FORMAT_VTK ? ".vtk" : ".vtp");
      io.SaveMesh(fn.c_str(), reg, mesh);

      vtkSmartPointer<vtkPolyData> loaded;
      if(format == GuidedMeshIO::FORMAT_STL)
        {
        vtkNew<vtkSTLReader> reader;
        reader->SetFileName(fn.c_str());
        reader->Update();
        loaded = reader->GetOutput();
        }
      else if(format == GuidedMeshIO::FORMAT_VTK)
        {
        vtkNew<vtkPolyDataReader> reader;
        reader->SetFileName(fn.c_str());
        reader->Update();
        loaded = reader->GetOutput();
        }
      else
        {
        vtkNew<vtkXMLPolyDataReader> reader;
        reader->SetFileName(fn.c_str());
        reader->Update();
        loaded = reader->GetOutput();
        }
      Check(loaded->GetNumberOfPolys() == mesh->GetNumberOfPolys() && loaded->GetNumberOfStrips() == 0,
            "export to " + fn + ": " + std::to_string(loaded->GetNumberOfPolys()) + " triangles, expected " +
            std::to_string(mesh->GetNumberOfPolys()));
      }
    }

  // 2. Gaussian smoothing. The reference must use the very same sigma, a
  // float: the smoothed 16-bit image is rounded, so the least difference in
  // the kernel changes some of its values by one.
  const float sigma = 0.8f;
  options->SetUseGaussianSmoothing(true);
  options->SetGaussianStandardDeviation(sigma);
  auto smooth = UpdateMeshes(pipeline, options, "Gaussian smoothing");
  Check(smooth.size() == plain.size(), "Gaussian smoothing: the number of meshes changed");
  for(auto &it : smooth)
    {
    // The same mesh as marching cubes gives for the 16-bit image of the label
    std::string name = "label " + std::to_string(it.first);
    short value = MultiLabelMeshPipeline::LabelMaskValue;
    auto ref = ReferenceMesh(ThresholdLabel<ShortImage>(image, it.first, value).GetPointer(), sigma);
    CompareWithReference(it.second, ref, image, 1e-3, name);

    // Close to the mesh of the float image of the label. Where the smoothed
    // image is nearly flat around zero, rounding it moves the surface more
    // than elsewhere, so the tolerance is loose.
    auto ref_float = ReferenceMesh(ThresholdLabel<FloatImage>(image, it.first, 1.0f).GetPointer(), sigma);
    CompareWithReference(it.second, ref_float, image, 0.05, name + ", float image", false);
    }

  if(!all_steps)
    return;

  // 3. Decimation and mesh smoothing. Each becomes the last filter of the pipeline.
  options->SetUseGaussianSmoothing(false);
  options->SetUseDecimation(true);
  auto decimated = UpdateMeshes(pipeline, options, "Decimation");
  for(auto &it : decimated)
    {
    vtkIdType n = it.second->GetNumberOfPolys();
    printf("    label %-22d %8d triangles\n", (int) it.first, (int) n);
    Check(it.second->GetNumberOfStrips() == 0, "decimation: the mesh has triangle strips");
    Check(n > 0 && n < n_plain[it.first], "decimation: the number of triangles is not smaller");
    }

  options->SetUseMeshSmoothing(true);
  auto both = UpdateMeshes(pipeline, options, "Decimation and mesh smoothing");
  for(auto &it : both)
    {
    Check(it.second->GetNumberOfStrips() == 0, "mesh smoothing: the mesh has triangle strips");
    Check(it.second->GetNumberOfPolys() == decimated[it.first]->GetNumberOfPolys(),
          "mesh smoothing: the number of triangles changed");
    }

  options->SetUseDecimation(false);
  auto smoothed = UpdateMeshes(pipeline, options, "Mesh smoothing");
  for(auto &it : smoothed)
    {
    Check(it.second->GetNumberOfStrips() == 0, "mesh smoothing: the mesh has triangle strips");
    Check(it.second->GetNumberOfPolys() == n_plain[it.first],
          "mesh smoothing: the number of triangles changed");
    }

  // Back to no smoothing: the earlier meshes must still be there, untouched
  // by the pipeline that made them, and the new ones must be the same
  options->SetUseMeshSmoothing(false);
  auto again = UpdateMeshes(pipeline, options, "No smoothing again");
  for(auto &it : again)
    {
    Check(plain[it.first]->GetNumberOfPolys() == n_plain[it.first],
          "an earlier mesh was changed by a later update");
    Check(it.second->GetNumberOfPolys() == n_plain[it.first] &&
          it.second->GetNumberOfPoints() == plain[it.first]->GetNumberOfPoints(),
          "no smoothing again: the mesh is different");
    }
}

/** 4. A level set: two overlapping balls, negative inside as in the snake */
static void TestLevelSet(const LabelImage *geometry)
{
  auto image = FloatImage::New();
  FloatImage::RegionType region;
  region.SetSize({{ 40, 36, 30 }});
  image->SetRegions(region);
  image->SetSpacing(geometry->GetSpacing());
  image->SetOrigin(geometry->GetOrigin());
  image->SetDirection(geometry->GetDirection());
  image->Allocate();
  for(itk::ImageRegionIteratorWithIndex<FloatImage> it(image, region); !it.IsAtEnd(); ++it)
    {
    auto idx = it.GetIndex();
    double d1 = std::sqrt(std::pow(idx[0] - 14.2, 2) + std::pow(idx[1] - 17.1, 2) + std::pow(idx[2] - 14.7, 2)) - 9.3;
    double d2 = std::sqrt(std::pow(idx[0] - 25.4, 2) + std::pow(idx[1] - 19.6, 2) + std::pow(idx[2] - 15.3, 2)) - 7.6;
    it.Set((float) std::min(d1, d2));
    }

  auto pipeline = LevelSetMeshPipeline::New();
  pipeline->SetImage(image);
  auto options = MeshOptions::New();
  pipeline->SetMeshOptions(options);
  pipeline->UpdateMesh();

  printf("  Level set\n");
  auto ref = ReferenceMesh(image.GetPointer(), 0.0);
  Check(pipeline->GetMesh()->GetNumberOfPolys() > 1000, "level set: the mesh is missing");
  CompareWithReference(pipeline->GetMesh(), ref, image, 1e-3, "level set");
}

} // namespace

int TestMeshPipeline(int argc, char *argv[])
{
  if(argc < 3)
    {
    std::cerr << "Usage: " << argv[0] << " TestMeshPipeline <testdata_dir> <temp_dir> [segmentation]" << std::endl;
    return 1;
    }

  std::string testdata = argv[1], temp_dir = argv[2];
  bool user_image = argc > 3;
  std::string fn = user_image ? argv[3] : testdata + "/MRIcrop-seg.gipl.gz";

  try
    {
    auto reader = itk::ImageFileReader<LabelImage>::New();
    reader->SetFileName(fn);
    reader->Update();
    LabelImage::Pointer image = reader->GetOutput();

    // The test segmentation is given an oblique direction and anisotropic
    // voxels. A segmentation of the user's keeps its own.
    if(!user_image)
      {
      LabelImage::SpacingType spacing;
      spacing[0] = 0.6; spacing[1] = 0.9; spacing[2] = 1.25;
      LabelImage::PointType origin;
      origin[0] = 12.5; origin[1] = -40.0; origin[2] = 7.25;
      double a = 0.3, b = 0.2;
      LabelImage::DirectionType rz, rx;
      rz.SetIdentity(); rx.SetIdentity();
      rz[0][0] = cos(a); rz[0][1] = -sin(a); rz[1][0] = sin(a); rz[1][1] = cos(a);
      rx[1][1] = cos(b); rx[1][2] = -sin(b); rx[2][1] = sin(b); rx[2][2] = cos(b);
      image->SetSpacing(spacing);
      image->SetOrigin(origin);
      image->SetDirection(rz * rx);
      }

    // The same image with the first axis flipped
    auto duplicator = itk::ImageDuplicator<LabelImage>::New();
    duplicator->SetInputImage(image);
    duplicator->Update();
    LabelImage::Pointer flipped = duplicator->GetOutput();
    auto direction = image->GetDirection();
    for(int r = 0; r < 3; r++)
      direction[r][0] = -direction[r][0];
    flipped->SetDirection(direction);

    std::vector<const char *> backends = { "Sequential" };
#if VTK_SMP_ENABLE_STDTHREAD
    backends.push_back("STDThread");
#endif

    for(const char *backend : backends)
      {
      vtkSMPTools::SetBackend(backend);
      for(LabelImage *img : { image.GetPointer(), flipped.GetPointer() })
        {
        printf("%s, %s (VTK SMP backend %s, %d threads)\n", fn.c_str(),
               img == image ? "as is" : "first axis flipped",
               vtkSMPTools::GetBackend(), vtkSMPTools::GetEstimatedNumberOfThreads());
        TestSegmentation(img, temp_dir, !user_image);
        if(!user_image)
          TestLevelSet(img);
        }
      }
    }
  catch(std::exception &exc)
    {
    std::cerr << "Exception: " << exc.what() << std::endl;
    return 1;
    }

  if(n_failures)
    {
    printf("%d checks failed\n", n_failures);
    return 1;
    }

  printf("All checks passed\n");
  return 0;
}
