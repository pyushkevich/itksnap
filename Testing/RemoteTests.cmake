# Tests of images and workspaces at remote URLs: those that need the internet
# (labelled "Remote") and those that run against remote_test_server.py on local
# ports. This file is included by Testing/SnapTesting.cmake, so paths are relative
# to the top of the source tree. GUITests.cmake uses GITHUB_TESTDATA_URL and
# SNAP_REMOTE_SERVER_TESTS, which are set here.

# Base URL for GitHub raw content used by the remote tests below.
set(GITHUB_TESTDATA_URL
  "itksnap-https://raw.githubusercontent.com/pyushkevich/itksnap/refs/heads/master/Testing/TestData")

# Test: load a single image over HTTPS and compare against the local copy.
add_test(NAME RemoteImageLoadTest_SingleImage
  COMMAND itksnap_logic_tests RemoteImageLoadTest
    --regression-test -g
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl.gz"
    "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")

# Test: a percent-encoded URL (here the "." of the extension, %2E). The URL
# must not be used as a printf format (where %2E is a conversion), and the
# downloaded file must get the decoded name so the format is detected.
add_test(NAME RemoteImageLoadTest_EncodedURL
  COMMAND itksnap_logic_tests RemoteImageLoadTest
    --regression-test -g
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl%2Egz"
    "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")

# Test: load a workspace that includes a standalone mesh layer over HTTPS
# and verify both the image layers and the mesh layer count match local.
add_test(NAME RemoteImageLoadTest_WorkspaceWithMesh
  COMMAND itksnap_logic_tests RemoteImageLoadTest
    --regression-test -w
    "${GITHUB_TESTDATA_URL}/MRIcrop-with-mesh.itksnap"
    "${TESTDATA_DIR}/MRIcrop-with-mesh.itksnap")

# Test: cache behaviour — clear the cache, download a file, verify the cache
# is populated with ETag/Last-Modified tokens, download again, and confirm
# the file was not re-written (304 conditional-GET hit).
add_test(NAME RemoteImageLoadTest_Cache
  COMMAND itksnap_logic_tests RemoteImageLoadTest
    --test-cache
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl.gz")

# Test: the history and the per-image settings of an image loaded from a URL
# use the URL, so the settings come back when it is opened again.
add_test(NAME RemoteImageLoadTest_URLKeys
  COMMAND itksnap_logic_tests RemoteImageLoadTest
    --test-url-keys
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl.gz?x=1")

# Test: save a workspace containing a layer loaded from a URL, check that the
# URL is stored as-is, and reopen it.
add_test(NAME RemoteImageLoadTest_SaveWorkspace
  COMMAND itksnap_logic_tests RemoteImageLoadTest
    --test-save-workspace
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl.gz"
    ${TEMP})

# Test: cancelling an HTTP download from the progress callback stops it
add_test(NAME RemoteImageLoadTest_Cancel
  COMMAND itksnap_logic_tests RemoteImageLoadTest
    --test-cancel
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl.gz")

set(SNAP_REMOTE_TESTS
  RemoteImageLoadTest_SingleImage
  RemoteImageLoadTest_EncodedURL
  RemoteImageLoadTest_WorkspaceWithMesh
  RemoteImageLoadTest_Cache
  RemoteImageLoadTest_SaveWorkspace
  RemoteImageLoadTest_Cancel
  RemoteImageLoadTest_URLKeys)

# Remote tests require network access; tag them so CI can skip them easily.
set_tests_properties(${SNAP_REMOTE_TESTS} PROPERTIES
  LABELS "Remote"
  TIMEOUT 120)

# Each remote test gets an application data directory of its own, away from
# the user's profile and from the other remote tests running in parallel: they
# all write to the download cache, and some clear it or write settings. The
# directory comes from APPDATA on Windows and HOME on Linux; on macOS the
# test's delegate puts it in the working directory.
foreach(_test ${SNAP_REMOTE_TESTS})
  set(_home "${CMAKE_CURRENT_BINARY_DIR}/Testing/${_test}_Home")
  file(MAKE_DIRECTORY ${_home})
  IF(WIN32)
    set_tests_properties(${_test} PROPERTIES ENVIRONMENT "APPDATA=${_home}")
  ELSEIF(APPLE)
    set_tests_properties(${_test} PROPERTIES WORKING_DIRECTORY "${_home}")
  ELSE()
    set_tests_properties(${_test} PROPERTIES ENVIRONMENT "HOME=${_home}")
  ENDIF()
endforeach()

# Test: offline check of the fw:// URL grammar. No network, no API key. HOME
# is pointed at an empty directory so a developer's ~/.fw/config.yml is not
# read and valid forms stop at the absent key prompt. The key lookup reads HOME
# before USERPROFILE on Windows too, so this works on every platform. No Remote
# label since it runs offline.
add_test(NAME RemoteImageLoadTest_FlywheelURLForms
  COMMAND itksnap_logic_tests RemoteImageLoadTest --test-fw-url-forms)
set(FW_URLFORMS_HOME "${CMAKE_CURRENT_BINARY_DIR}/Testing/FlywheelURLFormsHome")
file(MAKE_DIRECTORY ${FW_URLFORMS_HOME})
set_tests_properties(RemoteImageLoadTest_FlywheelURLForms PROPERTIES
  ENVIRONMENT "HOME=${FW_URLFORMS_HOME}"
  TIMEOUT 60)

# Tests against remote_test_server.py, which serves the test data over SFTP,
# HTTP and a mock Flywheel API on local ports while it runs the test command.
# They need no internet, so they are not labelled "Remote". They are only added
# when the Python module asyncssh is installed (checked at every configure, so
# installing it and re-running CMake adds them). If asyncssh goes missing later,
# the server exits with 77 and the test is reported as skipped.
# Each test passes a first port; the servers use it and the next two ports.
FIND_PACKAGE(Python3 COMPONENTS Interpreter QUIET)
SET(SNAP_REMOTE_SERVER_TESTS OFF)
IF(Python3_Interpreter_FOUND)
  EXECUTE_PROCESS(COMMAND ${Python3_EXECUTABLE} -c "import asyncssh"
    RESULT_VARIABLE _asyncssh_rc OUTPUT_QUIET ERROR_QUIET)
  IF(_asyncssh_rc EQUAL 0)
    SET(SNAP_REMOTE_SERVER_TESTS ON)
  ELSE()
    MESSAGE(STATUS "Python module asyncssh not found for ${Python3_EXECUTABLE}: "
                   "the remote server tests are not added")
  ENDIF()
ENDIF()
IF(SNAP_REMOTE_SERVER_TESTS)
  function(add_remote_server_test name first_port)
    math(EXPR _http_port "${first_port} + 1")
    math(EXPR _fw_port "${first_port} + 2")
    set(_root "${CMAKE_CURRENT_BINARY_DIR}/Testing/${name}_Server")
    add_test(NAME ${name}
      COMMAND ${Python3_EXECUTABLE}
        ${SNAP_SOURCE_DIR}/Testing/RemoteServer/remote_test_server.py
        --root ${_root} --data ${TESTDATA_DIR}
        --sftp-port ${first_port} --http-port ${_http_port} --fw-port ${_fw_port}
        ${ARGN})
    # The application data directory of the test is the working directory on
    # macOS (see the SNAP_REMOTE_TESTS loop above) and HOME elsewhere, which
    # the server sets
    set(_work "${CMAKE_CURRENT_BINARY_DIR}/Testing/${name}_Work")
    file(MAKE_DIRECTORY ${_work})
    set_tests_properties(${name} PROPERTIES
      WORKING_DIRECTORY ${_work}
      SKIP_RETURN_CODE 77
      TIMEOUT 120)
    IF(WIN32)
      set_tests_properties(${name} PROPERTIES ENVIRONMENT "APPDATA=${_work}")
    ENDIF()
  endfunction()

  # The servers themselves, checked with Python clients
  add_remote_server_test(RemoteServerSelfTest 8940 --self-test)

  # Downloads from the test server with key login and a known host key
  add_remote_server_test(RemoteImageLoadTest_SFTPServer 8943
    -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest
       --regression-test -g "sftp://testuser@127.0.0.1:8943/MRIcrop-orig.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")

  # Saving images to a URL: the server's copy, reopening it, replacing it (the
  # cached copy must go), and a failed upload
  foreach(_case "SFTP;8946;sftp;uploaded.nii.gz"
                "SCP;8949;scp;uploaded_scp.nii.gz")
    list(GET _case 0 _name)
    list(GET _case 1 _port)
    list(GET _case 2 _scheme)
    list(GET _case 3 _file)
    add_remote_server_test(RemoteSaveTest_${_name} ${_port}
      -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest
         --test-upload "${_scheme}://testuser@127.0.0.1:${_port}/${_file}"
         "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz" "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz"
         "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_${_name}_Server/sftp/${_file}")
  endforeach()

  # A format that writes two files: both must be uploaded
  set(_srv "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_MHD_Server/sftp")
  add_remote_server_test(RemoteSaveTest_MHD 8952
    -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest
       --test-upload-multifile "sftp://testuser@127.0.0.1:8952/uploaded.mhd"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz" "${_srv}/uploaded.mhd" "${_srv}/uploaded.raw")

  # A cancelled upload leaves the file on the server as it was
  add_remote_server_test(RemoteSaveTest_Cancel 8955
    -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest
       --test-upload-cancel "sftp://testuser@127.0.0.1:8955/MRIcrop-seg.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz"
       "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_Cancel_Server/sftp/MRIcrop-seg.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz")

  # Saving to the mock Flywheel server, with a direct URL and a find/ URL
  # (resolved by label to the acquisition a0001). The key in the client's
  # config has the host with its port, "127.0.0.1:<port>:<secret>".
  set(_fw_find "find/testgroup/TestProject/sub-01/ses-01/acquisitions/T1w")
  set(_fw_find_analysis "find/testgroup/TestProject/sub-01/ses-01/analyses/seg")
  foreach(_case "FlywheelDirect;8958;acquisitions/a0001;uploaded.nii.gz"
                "FlywheelFind;8961;${_fw_find};uploaded_find.nii.gz")
    list(GET _case 0 _name)
    list(GET _case 1 _port)
    list(GET _case 2 _container)
    list(GET _case 3 _file)
    math(EXPR _fw_port "${_port} + 2")
    add_remote_server_test(RemoteSaveTest_${_name} ${_port}
      -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest
         --test-upload "fw://127.0.0.1:${_fw_port}/${_container}/files/${_file}"
         "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz" "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz"
         "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_${_name}_Server/fw/acquisitions/a0001/${_file}")
  endforeach()

  # A wrong Flywheel API key is reported, not ignored
  add_remote_server_test(RemoteSaveTest_FlywheelBadKey 8964 --fw-config-key wrongkey
    -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest
       --test-upload-refused "fw://127.0.0.1:8966/acquisitions/a0001/files/uploaded.nii.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")

  # A cancelled Flywheel upload leaves the file as it was
  add_remote_server_test(RemoteSaveTest_FlywheelCancel 8967
    -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest
       --test-upload-cancel "fw://127.0.0.1:8969/acquisitions/a0001/files/MRIcrop-seg.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz"
       "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_FlywheelCancel_Server/fw/acquisitions/a0001/MRIcrop-seg.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz")

  # Downloads from the mock Flywheel server, by ID and by label
  foreach(_case "Direct;8970;acquisitions/a0001" "Find;8973;${_fw_find}")
    list(GET _case 0 _name)
    list(GET _case 1 _port)
    list(GET _case 2 _container)
    math(EXPR _fw_port "${_port} + 2")
    add_remote_server_test(RemoteImageLoadTest_Flywheel${_name} ${_port}
      -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest
         --regression-test -g "fw://127.0.0.1:${_fw_port}/${_container}/files/MRIcrop-orig.gipl.gz"
         "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")
  endforeach()

  # Saving a workspace opened from the server back to it, and under another
  # name next to it
  set(_ws MRIcrop-with-mesh.itksnap)
  add_remote_server_test(RemoteSaveTest_WorkspaceSFTP 8985
    -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest
       --test-workspace-upload "sftp://testuser@127.0.0.1:8985/${_ws}"
       "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_WorkspaceSFTP_Server/sftp/${_ws}"
       "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz")
  foreach(_case "Direct;8988;acquisitions/a0001" "Find;8991;${_fw_find}")
    list(GET _case 0 _name)
    list(GET _case 1 _port)
    list(GET _case 2 _container)
    math(EXPR _fw_port "${_port} + 2")
    add_remote_server_test(RemoteSaveTest_WorkspaceFlywheel${_name} ${_port}
      -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest
         --test-workspace-upload "fw://127.0.0.1:${_fw_port}/${_container}/files/${_ws}"
         "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_WorkspaceFlywheel${_name}_Server/fw/acquisitions/a0001/${_ws}"
         "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz")
  endforeach()

  # Flywheel analyses: files in them are saved to the analysis's session by
  # default; an analysis made by a gear refuses uploads (422) and one made by
  # hand refuses to replace a file (409)
  set(_fw "fw://127.0.0.1:8999")
  set(_seg MRIcrop-seg.gipl.gz)
  add_remote_server_test(RemoteSaveTest_FlywheelAnalysisURL 8997
    -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest --test-save-url
       "${_fw}/analyses/n0001/files/${_seg}" "${_fw}/sessions/e0001/files/${_seg}"
       "${_fw}/${_fw_find_analysis}/files/${_seg}" "${_fw}/sessions/e0001/files/${_seg}"
       "${_fw}/acquisitions/a0001/files/${_seg}" "${_fw}/acquisitions/a0001/files/${_seg}"
       "sftp://testuser@127.0.0.1:8997/${_seg}" "sftp://testuser@127.0.0.1:8997/${_seg}"
       "http://127.0.0.1:8998/${_seg}" "http://127.0.0.1:8998/${_seg}")
  add_remote_server_test(RemoteSaveTest_FlywheelAnalysisGear 9000
    -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest --test-upload-refused
       "fw://127.0.0.1:9002/analyses/n0001/files/new.nii.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz" "HTTP 422")
  add_remote_server_test(RemoteSaveTest_FlywheelAnalysisRepeat 9003
    -- $<TARGET_FILE:itksnap_logic_tests> RemoteImageLoadTest --test-upload-refused
       "fw://127.0.0.1:9005/analyses/n0002/files/MRIcrop-orig.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz" "HTTP 409")
ENDIF()

# Saving to an http(s) URL is refused before any connection is made
add_test(NAME RemoteSaveTest_HTTPRefused
  COMMAND itksnap_logic_tests RemoteImageLoadTest
    --test-upload-refused "https://127.0.0.1:1/uploaded.nii.gz"
    "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")
