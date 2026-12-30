#ifndef HTTPREMOTEIMAGESOURCE_H
#define HTTPREMOTEIMAGESOURCE_H

#include "ImageIORemote.h"

/**
 * HTTP/HTTPS remote image source.  Handles public URLs of the form
 *   http://host/path/to/image.nii.gz
 *   https://host/path/to/image.nii.gz
 * No authentication is performed; intended for publicly accessible datasets.
 * Uses RESTClient<GenericServerTraits> (libcurl) for the transfer.
 */
class HTTPRemoteImageSource : public RemoteImageSource
{
public:
  irisITKObjectMacro(HTTPRemoteImageSource, RemoteImageSource)

  std::string Download(const std::string &url) override;

protected:
  HTTPRemoteImageSource() {}
  virtual ~HTTPRemoteImageSource() {}
};

#endif // HTTPREMOTEIMAGESOURCE_H
