# eCAP EXIF metadata filter

eCAP adapter for stripping EXIF and other metadata from files, primarly JPEG.

## Installation

libecap and several other dependencies are required to build and use the adapter. libecap is available at http://e-cap.org/.

Dependencies:
* exiv2
* taglib
* libzip
* podofo

The adapter can be built and installed from sources, usually by running:

    $ ./bootstrap.sh
    $ ./configure
    $ make
    $ make install

**Note:** See README for more details.

## Configuration

* `tmp_filename_format`
    Set the format of temporary files that will be processed by the adapter.
* `memory_filesize_limit`
    Files with size greater than limit will be stored in temporary disk storage, otherwise processing will be done in RAM. Default is 512 Kb.
* `exclude_types`
    List of semicolon separated MIME types which shouldn't be handled by adapter.
* `workers`
    Number of worker threads used for metadata processing (1-64). Defaults to the available hardware concurrency, or 1 if unavailable.

Metadata processing runs asynchronously in a shared worker pool. The Squid/eCAP host thread receives and stores the complete request body, while file processing is performed by a worker. All eCAP host API calls remain on the host thread.

## Supported MIME types

* image/jpeg
* image/x-exv
* image/x-canon-cr2
* image/x-canon-crw
* image/tiff
* image/x-nikon-nef
* image/x-pentax-pef
* image/x-samsung-srw
* image/x-olympus-orf
* image/png
* image/pgf
* application/rdf+xml
* image/x-photoshop
* image/jp2
* audio/3gpp
* audio/3gpp2
* video/3gpp
* video/3gpp2
* audio/mp4
* audio/mp4a-latm
* audio/x-m4a
* video/mp4
* video/quicktime
* audio/mpeg
* audio/ogg
* application/pdf
* application/vnd.oasis.opendocument.text
* application/vnd.oasis.opendocument.presentation
* application/vnd.oasis.opendocument.spreadsheet
* application/vnd.oasis.opendocument.graphics
* application/vnd.openxmlformats-officedocument.wordprocessingml.document
* application/vnd.openxmlformats-officedocument.spreadsheetml.sheet
* application/vnd.openxmlformats-officedocument.presentationml.presentation

Adapter is capable of processing messages with MIME type multipart/form-data by parsing the message and applying corresponding filter for every part of the message.

Messages with MIME type application/octet-stream are handled in a special way by checking actual type of the message content and applying corresonding filter (if any).

## Implementation limitations

Processing capabilities depend on the selected metadata filter:

| Filter     | Memory | Disk (mmap) | Formats                                                                                         |
|------------|:------:|:-----------:|-------------------------------------------------------------------------------------------------|
| Exiv2      | Yes    | Yes         | Image and related formats handled by Exiv2; see [Supported MIME types](#supported-mime-types).   |
| MP4        | Yes    | Yes         | MP4, QuickTime, and 3GPP audio/video.                                                            |
| PDF        | Yes    | Yes         | `application/pdf`                                                                              |
| MP3        | No     | Yes         | `audio/mpeg`                                                                                   |
| Ogg Vorbis | No     | Yes         | `audio/ogg`                                                                                    |
| ODF        | No     | Yes         | OpenDocument text, presentation, spreadsheet, and graphics.                                     |
| OpenXML    | No     | Yes         | DOCX, XLSX, and PPTX.                                                                           |
| Runtime    | No     | Yes         | `application/octet-stream`; the detected filter determines format support.                      |

`memory_filesize_limit` selects the initial storage for the request body. Filters marked `Memory: No` are processed from a temporary file regardless of that setting. Disk processing uses memory-mapped I/O; it does not require copying the complete file into a separate memory buffer.

For `multipart/form-data`, the adapter parses the message and applies the matching filter to each part. Each part uses the storage and processing capabilities of its selected filter.

## Squid configuration

Example configuration for stripping metadata from outgoing requests.

    ecap_enable on
    loadable_modules /usr/local/lib/ecap_adapter_exif.so
    ecap_service eReqmod reqmod_precache ecap://www.thecacheworks.com/ecap-exif-filter [memory_filesize_limit=1048576] [workers=4]

    adaptation_service_set reqFilter eReqmod
    adaptation_access reqFilter allow all

To log debug messages use:

    debug_options ALL,1 93,9
