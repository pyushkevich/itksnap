// Test: the image minimum and maximum from TDigestImageFilter when it samples
// the image (SetLog2SamplingRate > 0), which ITK-SNAP does for images with
// more than a million values. Only some of the values go into the t-digest
// then, so the filter keeps track of the true min and max of all the values
// and adds them to the digest at the end. We check that the min and max come
// out exact:
//
//   1. for an image whose values are all negative (the max used to start out
//      as the smallest positive float, and came out as about 0);
//   2. for an image with one low and one high voxel that sampling would
//      almost always miss (the true min used to be left out);
//   3. for a float image whose first half is NaN, split over several threads,
//      so that some threads see no finite values at all (their digests were
//      empty, and asking an empty digest for its min threw);
//   4. for an image with fewer values than the sampling rate, so that nothing
//      is sampled at all (an empty digest again);
//   5. for an integer image, where the same code runs with integer types.

#include <itkImage.h>
#include <itkImageRegionIteratorWithIndex.h>
#include "TDigestImageFilter.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <string>

namespace
{

static int n_failures = 0;

static void check(bool condition, const std::string &what)
{
  std::cout << (condition ? "  ok    " : "  FAIL  ") << what << std::endl;
  if(!condition)
    n_failures++;
}

template <class TImage>
typename TImage::Pointer MakeImage(unsigned int nx, unsigned int ny, unsigned int nz)
{
  auto img = TImage::New();
  typename TImage::RegionType region;
  region.SetSize({{ nx, ny, nz }});
  img->SetRegions(region);
  img->Allocate();
  return img;
}

// Run the filter with sampling, over several threads, and get the min and
// max. If the filter throws, that is reported as a failure
template <class TImage>
bool MinMax(TImage *img, int log2_sampling_rate, float &vmin, float &vmax)
{
  try
    {
    using FilterType = TDigestImageFilter<TImage>;
    auto filter = FilterType::New();
    filter->SetInput(img);
    filter->SetLog2SamplingRate(log2_sampling_rate);
    filter->SetNumberOfWorkUnits(8);
    filter->Update();
    vmin = filter->GetTDigest()->GetImageMinimum();
    vmax = filter->GetTDigest()->GetImageMaximum();
    return true;
    }
  catch(std::exception &exc)
    {
    std::cout << "  the filter threw: " << exc.what() << std::endl;
    return false;
    }
}

static std::string str(float vmin, float vmax)
{
  return "min " + std::to_string(vmin) + ", max " + std::to_string(vmax);
}

} // namespace

int TestTDigestSampling(int, char *[])
{
  using FloatImage = itk::Image<float, 3>;
  using ShortImage = itk::Image<short, 3>;
  std::mt19937 rng(42);
  float vmin, vmax;

  std::cout << "All negative values" << std::endl;
  {
  // Random values in [-1000, -10], with the extremes put in on purpose
  auto img = MakeImage<FloatImage>(64, 64, 64);
  std::uniform_real_distribution<float> dist(-990.0f, -20.0f);
  for(itk::ImageRegionIteratorWithIndex<FloatImage> it(img, img->GetBufferedRegion()); !it.IsAtEnd(); ++it)
    it.Set(dist(rng));
  img->SetPixel({{ 10, 20, 30 }}, -1000.0f);
  img->SetPixel({{ 40, 50, 60 }}, -10.0f);
  bool ran = MinMax(img.GetPointer(), 4, vmin, vmax);
  check(ran && vmin == -1000.0f && vmax == -10.0f, "the min and max are exact (" + str(vmin, vmax) + ")");
  }

  std::cout << "One outlying voxel at each end" << std::endl;
  {
  // Values in [0, 100], one voxel at -500 and one at 700. Sampling every
  // 16th value would miss each of them most of the time
  auto img = MakeImage<FloatImage>(64, 64, 64);
  std::uniform_real_distribution<float> dist(0.0f, 100.0f);
  for(itk::ImageRegionIteratorWithIndex<FloatImage> it(img, img->GetBufferedRegion()); !it.IsAtEnd(); ++it)
    it.Set(dist(rng));
  img->SetPixel({{ 5, 6, 7 }}, -500.0f);
  img->SetPixel({{ 50, 51, 52 }}, 700.0f);
  bool ran = MinMax(img.GetPointer(), 4, vmin, vmax);
  check(ran && vmin == -500.0f && vmax == 700.0f, "the outliers are the min and max (" + str(vmin, vmax) + ")");
  }

  std::cout << "Half the image is NaN" << std::endl;
  {
  // The first 32 of 64 slices are NaN. The threads split the image along z,
  // so half of the 8 threads see nothing but NaN
  auto img = MakeImage<FloatImage>(64, 64, 64);
  std::uniform_real_distribution<float> dist(1.0f, 2.0f);
  for(itk::ImageRegionIteratorWithIndex<FloatImage> it(img, img->GetBufferedRegion()); !it.IsAtEnd(); ++it)
    it.Set(it.GetIndex()[2] < 32 ? std::numeric_limits<float>::quiet_NaN() : dist(rng));
  img->SetPixel({{ 1, 2, 40 }}, 0.5f);
  img->SetPixel({{ 3, 4, 50 }}, 3.0f);
  bool ran = MinMax(img.GetPointer(), 4, vmin, vmax);
  check(ran && vmin == 0.5f && vmax == 3.0f,
        "threads with no finite values don't throw, and the min and max are exact (" + str(vmin, vmax) + ")");
  }

  std::cout << "Fewer values than the sampling rate" << std::endl;
  {
  // 64 values, sampling every 256th: nothing is sampled
  auto img = MakeImage<FloatImage>(4, 4, 4);
  for(itk::ImageRegionIteratorWithIndex<FloatImage> it(img, img->GetBufferedRegion()); !it.IsAtEnd(); ++it)
    it.Set(it.GetIndex()[0] + 10.0f * it.GetIndex()[1] + 100.0f * it.GetIndex()[2]);
  bool ran = MinMax(img.GetPointer(), 8, vmin, vmax);
  check(ran && vmin == 0.0f && vmax == 333.0f,
        "an image too small to sample still gives its min and max (" + str(vmin, vmax) + ")");
  }

  std::cout << "An integer image" << std::endl;
  {
  // CT-like values, with an outlier at each end
  auto img = MakeImage<ShortImage>(64, 64, 64);
  std::uniform_int_distribution<int> dist(-1000, 2000);
  for(itk::ImageRegionIteratorWithIndex<ShortImage> it(img, img->GetBufferedRegion()); !it.IsAtEnd(); ++it)
    it.Set((short) dist(rng));
  img->SetPixel({{ 9, 9, 9 }}, -3024);
  img->SetPixel({{ 60, 60, 60 }}, 3071);
  bool ran = MinMax(img.GetPointer(), 4, vmin, vmax);
  check(ran && vmin == -3024.0f && vmax == 3071.0f, "the min and max are exact (" + str(vmin, vmax) + ")");
  }

  std::cout << (n_failures ? "FAILED: " + std::to_string(n_failures) + " check(s)" : "PASSED") << std::endl;
  return n_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
