#include "IRISApplication.h"
#include "UIReporterDelegates.h"
#include "itksys/SystemTools.hxx"

namespace
{

class DummySystemInfoDelegate : public SystemInfoDelegate
{
public:

  DummySystemInfoDelegate(const char *argv0) 
    {
    m_ExecutableName = argv0; 
    }

  virtual std::string GetApplicationDirectory()
    {
    return itksys::SystemTools::GetFilenamePath(m_ExecutableName);
    }

  virtual std::string GetApplicationFile()
    {
    return m_ExecutableName;
    }

  virtual std::string GetApplicationPermanentDataLocation()
    {
    return std::string(".itksnap.test");
    }

  virtual std::string GetUserDocumentsLocation()
    {
    return std::string(".itksnap.test");
    }

  virtual std::string GetTempDirectory()
    {
    return std::string("/tmp");
    }

  virtual std::string EncodeServerURL(const std::string &url)
    {
    return url;
    }


  typedef SystemInfoDelegate::GrayscaleImage GrayscaleImage;
  typedef SystemInfoDelegate::RGBAPixelType RGBAPixelType;
  typedef SystemInfoDelegate::RGBAImageType RGBAImageType;

  virtual void LoadResourceAsImage2D(std::string tag, GrayscaleImage *image) {}
  virtual void LoadResourceAsRegistry(std::string tag, Registry &reg) {}
  virtual void WriteRGBAImage2D(std::string file, RGBAImageType *image) {}

protected:
  std::string m_ExecutableName;
};

class DummyColorMapPresetNameSource : public AbstractColorMapPresetNameSource
{
public:
  virtual std::string GetPresetName(ColorMap::SystemPreset preset, bool translated) override
  {
    std::string label = "Color Map " + std::to_string(static_cast<int>(preset));
    return label;
  }
};

} // namespace

int IRISApplicationTest(int argc, char *argv[])
{
  DummySystemInfoDelegate sidel(argv[0]);
  SystemInterface::SetSystemInfoDelegate(&sidel);

  DummyColorMapPresetNameSource color_map_source;
  ColorMap::SetColorMapPresetNameSource(&color_map_source);

  IRISApplication::Pointer app = IRISApplication::New();
  return 0;
}
