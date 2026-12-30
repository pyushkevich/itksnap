#ifndef SCPREMOTEIMAGESOURCE_H
#define SCPREMOTEIMAGESOURCE_H

#include "ImageIORemote.h"

/**
 * SCP/SFTP-based remote image source.  Handles URLs of the form
 *   scp://[user@]host[:port]/absolute/path/to/image.nii.gz
 *   sftp://[user@]host[:port]/absolute/path/to/image.nii.gz
 */
class SCPRemoteImageSource : public RemoteImageSource
{
public:
  irisITKObjectMacro(SCPRemoteImageSource, RemoteImageSource)

  std::string Download(const std::string &url) override;

  bool CanUpload() const override { return true; }

  /**
   * The file is written under a temporary name in the target's directory and
   * then renamed over the target, so that a failed or cancelled upload leaves
   * the existing remote file as it was.
   */
  void Upload(const std::string &local_path, const std::string &url) override;

protected:
  SCPRemoteImageSource() {}
  virtual ~SCPRemoteImageSource() {}
};

#endif // SCPREMOTEIMAGESOURCE_H
